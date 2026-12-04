@echo off
rem get_mesa.bat: downloads the pinned release of mesa-dist-win, Mesa's
rem OpenGL built for Windows, into deps\mesa-windows (or RIG_MESA_DIR),
rem keeping only the two files its software renderer, llvmpipe, needs:
rem   - opengl32.dll, Mesa's OpenGL for Windows (WGL), which a program loads
rem     in place of Windows' own when it's in the program's directory, since
rem     opengl32.dll isn't one of the DLLs Windows always takes from
rem     System32 (KnownDLLs); and
rem   - libgallium_wgl.dll, the renderers opengl32.dll loads from beside
rem     itself, llvmpipe among them, which draws on the CPU.
rem They're for the tests only: the runner copies both beside each build of
rem tests\raylib\window.rig, which opens a window, and sets GALLIUM_DRIVER
rem to llvmpipe, so the window opens and draws the same on any machine,
rem with or without a GPU or its driver's OpenGL 3.3 (CONTRIBUTING.md,
rem "Tests"). Without GALLIUM_DRIVER Mesa may take the GPU through D3D12,
rem where tests\raylib\window.rig was seen to die before drawing, and a
rem program that only opened and closed a window to hang in CloseWindow.
rem Nothing here is committed or packed into a release: a raylib program
rem uses the machine's own OpenGL.
rem
rem The release's x64\ holds both, among others (EGL, GLES, Vulkan, OpenCL
rem and video drivers) that nothing here uses. Running it again extracts
rem both again over what's there; the archive is deleted once they're out,
rem and kept if a step fails, so the next run needn't download it again.
rem
rem The version is pinned on purpose: changing it is a deliberate change to
rem this file and its checksum, and to third_party\README.md.
rem curl.exe, certutil and tar.exe (which reads .7z) ship with Windows 10
rem and later.

setlocal
cd /d "%~dp0\.."

set VERSION=26.3.1
set ARCHIVE=mesa3d-%VERSION%-release-msvc.7z
set SHA256=64e84cf13d67dd354640bf443ed0445e6a83afd06a5729f0750b3744d633b3f1
set URL=https://github.com/pal1000/mesa-dist-win/releases/download/%VERSION%/%ARCHIVE%
set DEST=%RIG_MESA_DIR%
if "%DEST%"=="" set DEST=deps\mesa-windows

if not exist deps mkdir deps
if not exist "%DEST%" mkdir "%DEST%"
if not exist "deps\%ARCHIVE%" (
    echo downloading %URL%
    rem -C -: resume a broken download where it stopped.
    curl.exe -fL -C - -o "deps\%ARCHIVE%.part" "%URL%" || exit /b 1
    move /y "deps\%ARCHIVE%.part" "deps\%ARCHIVE%" >nul || exit /b 1
)

rem certutil prints the hash on its second line.
set ACTUAL=
for /f "skip=1 delims=" %%h in ('certutil -hashfile "deps\%ARCHIVE%" SHA256') do if not defined ACTUAL set ACTUAL=%%h
set ACTUAL=%ACTUAL: =%
if /i not "%ACTUAL%"=="%SHA256%" (
    echo get_mesa.bat: deps\%ARCHIVE% doesn't match the pinned checksum; delete it and run again 1>&2
    exit /b 1
)

echo extracting into %DEST%
rem "%DEST%\." rather than "%DEST%": a DEST ending in a backslash would
rem otherwise end in \", which tar reads as a quote, the rest of the line
rem then being taken as part of the directory.
"%SystemRoot%\System32\tar.exe" -xf "deps\%ARCHIVE%" -C "%DEST%\." --strip-components=1 x64/opengl32.dll x64/libgallium_wgl.dll || exit /b 1

del "deps\%ARCHIVE%"
echo Mesa %VERSION%'s llvmpipe is in %DEST%
