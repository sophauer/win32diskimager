/**********************************************************************
 *  This program is free software; you can redistribute it and/or     *
 *  modify it under the terms of the GNU General Public License       *
 *  as published by the Free Software Foundation; either version 2    *
 *  of the License, or (at your option) any later version.            *
 *                                                                    *
 *  This program is distributed in the hope that it will be useful,   *
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of    *
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the     *
 *  GNU General Public License for more details.                      *
 *                                                                    *
 *  You should have received a copy of the GNU General Public License *
 *  along with this program; if not, see http://gnu.org/licenses/     *
 *  ---                                                               *
 *  Copyright (C) 2009-2017 ImageWriter developers                    *
 *                 https://sourceforge.net/projects/win32diskimager/  *
 **********************************************************************/

#ifndef WINVER
#define WINVER 0x0601
#endif

#include <QDir>
#include <QFileInfo>
#include <QList>
#include <QPair>
#include <string>
#include <windows.h>
#include <winnetwk.h>
#include "userfileaccess.h"

namespace
{

// Errors that can come from the logon session (no drive mapping, no
// credentials) rather than from the file or the network itself.
bool isSessionDependentError(DWORD error)
{
    switch (error)
    {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
    case ERROR_INVALID_DRIVE:
    case ERROR_ACCESS_DENIED:
    case ERROR_NETWORK_ACCESS_DENIED:
    case ERROR_BAD_NET_NAME:
    case ERROR_LOGON_FAILURE:
    case ERROR_NOT_CONNECTED:
    case ERROR_CONNECTION_UNAVAIL:
    case ERROR_SESSION_CREDENTIAL_CONFLICT:
        return true;
    default:
        return false;
    }
}

bool getLogonSessionId(HANDLE token, LUID *sessionId)
{
    TOKEN_STATISTICS statistics;
    DWORD length = 0;
    if (!GetTokenInformation(token, TokenStatistics, &statistics, sizeof(statistics), &length))
    {
        return false;
    }
    *sessionId = statistics.AuthenticationId;
    return true;
}

// An impersonation token for the user who owns the desktop shell, or NULL if
// there is no shell or it runs in our own logon session (then impersonating
// it would change nothing).
HANDLE getShellUserToken()
{
    HWND shellWindow = GetShellWindow();
    DWORD shellProcessId = 0;
    if (shellWindow == NULL || GetWindowThreadProcessId(shellWindow, &shellProcessId) == 0 ||
            shellProcessId == 0 || shellProcessId == GetCurrentProcessId())
    {
        return NULL;
    }

    HANDLE shellProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, shellProcessId);
    if (shellProcess == NULL)
    {
        return NULL;
    }
    HANDLE userToken = NULL;
    HANDLE shellToken = NULL;
    if (OpenProcessToken(shellProcess, TOKEN_QUERY | TOKEN_DUPLICATE, &shellToken))
    {
        HANDLE ownToken = NULL;
        LUID ownSession, shellSession;
        bool sameSession = OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &ownToken) &&
                getLogonSessionId(ownToken, &ownSession) &&
                getLogonSessionId(shellToken, &shellSession) &&
                ownSession.LowPart == shellSession.LowPart &&
                ownSession.HighPart == shellSession.HighPart;
        if (ownToken != NULL)
        {
            CloseHandle(ownToken);
        }
        if (!sameSession &&
                !DuplicateTokenEx(shellToken, TOKEN_QUERY | TOKEN_IMPERSONATE, NULL,
                                  SecurityImpersonation, TokenImpersonation, &userToken))
        {
            userToken = NULL;
        }
        CloseHandle(shellToken);
    }
    CloseHandle(shellProcess);
    return userToken;
}

// While it exists, the calling thread acts as the shell user (if there is one
// in another logon session, see getShellUserToken).
class ShellUserImpersonation
{
public:
    ShellUserImpersonation()
    {
        HANDLE token = getShellUserToken();
        if (token != NULL)
        {
            active = ImpersonateLoggedOnUser(token) != FALSE;
            CloseHandle(token);
        }
    }
    ~ShellUserImpersonation()
    {
        if (active)
        {
            RevertToSelf();
        }
    }
    bool isActive() const { return active; }

private:
    bool active = false;
    ShellUserImpersonation(const ShellUserImpersonation &) = delete;
    ShellUserImpersonation &operator=(const ShellUserImpersonation &) = delete;
};

std::wstring toNativePath(const QString &path)
{
    return QDir::toNativeSeparators(path).toStdWString();
}

// The share ("\\server\share") that a drive ("Z:") is connected to, as the
// calling thread sees it, or an empty string if it is not a connected network
// drive. Call it while impersonating the user to look at the user's drives.
QString getNetworkDriveShare(const QString &drive)
{
    const std::wstring local = drive.toStdWString();
    wchar_t target[1024];
    if (QueryDosDeviceW(local.c_str(), target, sizeof(target) / sizeof(target[0])) == 0)
    {
        return QString();   // no such drive
    }

    wchar_t remote[1024];
    DWORD length = sizeof(remote) / sizeof(remote[0]);
    DWORD result = WNetGetConnectionW(local.c_str(), remote, &length);
    if (result == NO_ERROR)
    {
        return QString::fromWCharArray(remote);
    }
    if (result == ERROR_CONNECTION_UNAVAIL)
    {
        return QString();   // remembered, but not connected now
    }

    // Read it from the redirector path instead, for example
    // \Device\LanmanRedirector\;Z:00000000004148f4\192.168.90.251\homeroot
    const QStringList parts = QString::fromWCharArray(target).split(QLatin1Char('\\'));
    for (int i = 0; i < parts.size(); ++i)
    {
        const QString &part = parts.at(i);
        if (part.size() > 3 && part.at(0) == QLatin1Char(';') && part.at(2) == QLatin1Char(':') &&
                part.at(1).toUpper() == drive.at(0).toUpper())
        {
            const QStringList share = parts.mid(i + 1);
            if (share.size() >= 2 && !share.at(0).isEmpty() && !share.at(1).isEmpty())
            {
                return QStringLiteral("\\\\") + share.join(QLatin1Char('\\'));
            }
            break;
        }
    }
    return QString();
}

} // namespace

HANDLE openFileWithUserFallback(const QString &path, DWORD access, DWORD shareMode,
                                DWORD creationDisposition, DWORD flagsAndAttributes)
{
    const std::wstring nativePath = toNativePath(path);
    HANDLE handle = CreateFileW(nativePath.c_str(), access, shareMode, NULL,
                                creationDisposition, flagsAndAttributes, NULL);
    DWORD error = GetLastError();
    if (handle == INVALID_HANDLE_VALUE && isSessionDependentError(error))
    {
        ShellUserImpersonation asUser;
        if (asUser.isActive())
        {
            handle = CreateFileW(nativePath.c_str(), access, shareMode, NULL,
                                 creationDisposition, flagsAndAttributes, NULL);
            if (handle == INVALID_HANDLE_VALUE)
            {
                error = GetLastError();
            }
        }
    }
    if (handle == INVALID_HANDLE_VALUE)
    {
        SetLastError(error);
    }
    return handle;
}

bool getDiskFreeSpaceWithUserFallback(const QString &directory, unsigned long long *freeBytes)
{
    QString nativeDirectory = QDir::toNativeSeparators(directory);
    if (!nativeDirectory.endsWith(QLatin1Char('\\')))
    {
        nativeDirectory += QLatin1Char('\\');
    }
    const std::wstring nativePath = nativeDirectory.toStdWString();
    ULARGE_INTEGER freeSpace;
    BOOL ok = GetDiskFreeSpaceExW(nativePath.c_str(), NULL, NULL, &freeSpace);
    DWORD error = GetLastError();
    if (!ok && isSessionDependentError(error))
    {
        ShellUserImpersonation asUser;
        if (asUser.isActive())
        {
            ok = GetDiskFreeSpaceExW(nativePath.c_str(), NULL, NULL, &freeSpace);
            if (!ok)
            {
                error = GetLastError();
            }
        }
    }
    if (!ok)
    {
        SetLastError(error);
        return false;
    }
    *freeBytes = freeSpace.QuadPart;
    return true;
}

ImageFileInfo getImageFileInfo(const QString &path)
{
    ImageFileInfo info;
    if (path.isEmpty())
    {
        return info;
    }

    QFileInfo fileInfo(path);
    if (fileInfo.exists())
    {
        info.exists = true;
        info.isFile = fileInfo.isFile();
        info.readable = fileInfo.isReadable();
        info.writable = fileInfo.isWritable();
        info.size = fileInfo.size();
        return info;
    }

    // This process cannot see it, but the user may (e.g. on a mapped NAS drive).
    HANDLE handle = openFileWithUserFallback(path, GENERIC_READ,
                                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                             OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS);
    if (handle == INVALID_HANDLE_VALUE)
    {
        if (GetLastError() == ERROR_ACCESS_DENIED)
        {
            // it is there, but we may not read it
            info.exists = true;
            info.isFile = true;
        }
        return info;
    }
    BY_HANDLE_FILE_INFORMATION data;
    if (GetFileInformationByHandle(handle, &data))
    {
        info.exists = true;
        info.isFile = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
        info.readable = true;
        info.writable = (data.dwFileAttributes & FILE_ATTRIBUTE_READONLY) == 0;
        info.size = ((long long)data.nFileSizeHigh << 32) | data.nFileSizeLow;
    }
    CloseHandle(handle);
    return info;
}

QStringList connectUserNetworkDrives(HWND owner, QStringList *declined)
{
    QStringList connected;

    // The user's connected network drives that this session lacks.
    // (GetLogicalDrives is per process, so it shows this session's drives
    // even while impersonating.)
    const DWORD ownDrives = GetLogicalDrives();
    QList<QPair<QString, QString> > missing;   // drive, share
    {
        ShellUserImpersonation asUser;
        if (!asUser.isActive())
        {
            return connected;   // same session as the user: nothing is missing
        }
        for (int i = 0; i < 26; ++i)
        {
            const QString drive = QString(QChar('A' + i)) + QLatin1Char(':');
            if ((ownDrives & (1u << i)) != 0 || (declined != NULL && declined->contains(drive)))
            {
                continue;
            }
            const QString share = getNetworkDriveShare(drive);
            if (!share.isEmpty())
            {
                missing.append(qMakePair(drive, share));
            }
        }
    }

    // Connect them as this process, in this session.
    for (int i = 0; i < missing.size(); ++i)
    {
        std::wstring local = missing.at(i).first.toStdWString();
        std::wstring remote = missing.at(i).second.toStdWString();
        NETRESOURCEW resource;
        ZeroMemory(&resource, sizeof(resource));
        resource.dwType = RESOURCETYPE_DISK;
        resource.lpLocalName = &local[0];
        resource.lpRemoteName = &remote[0];
        // No CONNECT_UPDATE_PROFILE: the user profile (shared with the user's
        // own session) is not changed.
        DWORD result = WNetAddConnection3W(owner, &resource, NULL, NULL, CONNECT_INTERACTIVE);
        if (result == NO_ERROR)
        {
            connected.append(missing.at(i).first);
        }
        else if (result == ERROR_CANCELLED && declined != NULL)
        {
            declined->append(missing.at(i).first);
        }
    }
    return connected;
}

void disconnectNetworkDrives(const QStringList &drives)
{
    for (int i = 0; i < drives.size(); ++i)
    {
        // dwFlags 0: the user's remembered connections in the profile stay.
        WNetCancelConnection2W(drives.at(i).toStdWString().c_str(), 0, FALSE);
    }
}
