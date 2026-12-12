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

#ifndef USERFILEACCESS_H
#define USERFILEACCESS_H

#ifndef WINVER
#define WINVER 0x0601
#endif

#include <QString>
#include <QStringList>
#include <windows.h>

// Image files on a NAS / network share (SMB)
// -----------------------------------------
// Win32DiskImager must run elevated to write raw disks. With UAC, the
// elevated process runs in a different logon session than the rest of the
// user's desktop, so it does not see the user's mapped network drives (for
// example a NAS mapped as Z:) and it does not have the credentials the user
// connected to the share with.
//
// The functions below first do the normal call. If that fails in a way that
// can be caused by the logon session, they try once more while the calling
// thread impersonates the interactive user (the owner of the desktop shell,
// normally explorer.exe), and then revert. A handle opened that way stays
// usable afterwards.

// CreateFileW with the fallback above. On failure, GetLastError() tells why.
HANDLE openFileWithUserFallback(const QString &path, DWORD access, DWORD shareMode,
                                DWORD creationDisposition, DWORD flagsAndAttributes);

// Total free bytes on the volume holding the given directory
// (GetDiskFreeSpaceExW), with the fallback above. On failure, GetLastError()
// tells why.
bool getDiskFreeSpaceWithUserFallback(const QString &directory, unsigned long long *freeBytes);

struct ImageFileInfo
{
    bool exists = false;
    bool isFile = false;
    bool readable = false;
    bool writable = false;
    long long size = 0;
};

// What QFileInfo tells about a file, but also for a file that only the user's
// own (non-elevated) logon session can reach.
ImageFileInfo getImageFileInfo(const QString &path);

// Network drives in the Browse dialog
// -----------------------------------
// The file dialog lists only the drives of this process's own logon session,
// so a NAS the user mapped as Z: is missing there. For every network drive
// that the user's own session has connected and this one lacks, this
// connects the same share under the same letter in this session too. It is
// not remembered in the user profile, so the user's own drive mappings stay
// as they are. If this session has no credentials for a share, Windows asks
// for them (owner is the parent window of that prompt); the letters of
// shares the user declined to log on to are added to *declined and skipped
// from then on. Returns the drives connected, e.g. ("Z:"), to hand to
// disconnectNetworkDrives when the program ends.
QStringList connectUserNetworkDrives(HWND owner, QStringList *declined);

// Takes away drives that connectUserNetworkDrives connected. A drive still in
// use, by this or another elevated process, is left connected.
void disconnectNetworkDrives(const QStringList &drives);

#endif // USERFILEACCESS_H
