@echo off
rem ======================================================================
rem  Builds Win32DiskImager as a portable program (no installation needed):
rem
rem    dist\Win32DiskImager-portable\        the program folder; copy it
rem                                           anywhere (USB stick, NAS, ...)
rem                                           and run Win32DiskImager.exe
rem    dist\Win32DiskImager-portable.zip     the same folder, zipped
rem
rem  Settings are kept in Win32DiskImager.ini next to the executable.
rem
rem  Requirements:
rem    - Visual Studio 2022 or its Build Tools, with the C++ workload
rem    - a 64-bit MSVC build of Qt 6; point QTDIR at it, for example
rem        set QTDIR=C:\Qt\6.8.0\msvc2022_64
rem ======================================================================
setlocal EnableExtensions

set "ROOT=%~dp0"
set "ROOT=%ROOT:~0,-1%"
set "BUILD=%ROOT%\build-portable"
set "DIST=%ROOT%\dist\Win32DiskImager-portable"
set "ZIP=%ROOT%\dist\Win32DiskImager-portable.zip"

if "%QTDIR%"=="" (
    echo QTDIR is not set. Set it to your Qt folder, e.g.  set QTDIR=C:\Qt\6.8.0\msvc2022_64
    exit /b 1
)
if not exist "%QTDIR%\bin\qmake.exe" (
    echo "%QTDIR%\bin\qmake.exe" not found. QTDIR must point to a Qt 6 MSVC build.
    exit /b 1
)

rem --- 64-bit MSVC environment ----------------------------------------
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo Visual Studio 2022 / Build Tools not found.
    exit /b 1
)
set "VSDIR="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (
    echo Visual Studio with the C++ x64 compiler not found.
    exit /b 1
)
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1

rem --- compile ---------------------------------------------------------
if exist "%BUILD%" rmdir /s /q "%BUILD%"
if exist "%DIST%" rmdir /s /q "%DIST%"
if exist "%ZIP%" del /q "%ZIP%"
mkdir "%BUILD%" || exit /b 1
mkdir "%DIST%" || exit /b 1

pushd "%BUILD%"
"%QTDIR%\bin\qmake.exe" "%ROOT%\src\DiskImager.pro" "CONFIG+=release" "CONFIG-=debug_and_release" -after "TARGET=Win32DiskImager" "DESTDIR=%DIST%"
if errorlevel 1 ( popd & echo qmake failed. & exit /b 1 )
nmake /nologo
if errorlevel 1 ( popd & echo Build failed. & exit /b 1 )
popd

rem --- make the folder self-contained ---------------------------------
rem Qt libraries, platform plugin, styles, Qt's own translations (only what a
rem Qt Widgets program needs: no network, TLS or Direct3D shader compilers)
"%QTDIR%\bin\windeployqt.exe" --release --no-compiler-runtime --no-system-d3d-compiler --no-system-dxc-compiler --no-opengl-sw ^
    --no-network --skip-plugin-types tls,networkinformation,generic ^
    --translations de,es,fr,it,ja,ko,nl,pl,zh_CN,zh_TW ^
    "%DIST%\Win32DiskImager.exe"
if errorlevel 1 ( echo windeployqt failed. & exit /b 1 )

rem Visual C++ runtime, app-local, so nothing has to be installed first
for %%f in (msvcp140.dll msvcp140_1.dll msvcp140_2.dll vcruntime140.dll vcruntime140_1.dll) do (
    copy /y "%VCToolsRedistDir%x64\Microsoft.VC143.CRT\%%f" "%DIST%\" >nul || exit /b 1
)

for %%f in (README.txt Changelog.txt License.txt GPL-2 LGPL-2.1) do copy /y "%ROOT%\%%f" "%DIST%\" >nul

rem --- zip -------------------------------------------------------------
powershell -NoProfile -Command "Compress-Archive -Path '%DIST%' -DestinationPath '%ZIP%' -Force"
if errorlevel 1 ( echo Creating the zip failed. & exit /b 1 )

echo.
echo Portable program: %DIST%
echo Zip:              %ZIP%
endlocal
