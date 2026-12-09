@echo off
rem get_raylib.bat: downloads the pinned raylib release and builds its C
rem library from source, with the pinned clang, into modules\raylib\lib,
rem where the raylib module (modules\raylib, spec 10.11) links it from. It
rem writes:
rem   modules\raylib\lib\raylib.lib
rem              the static library, which rig build links by default
rem   modules\raylib\lib\raylib.dll
rem              the DLL, which rig build --dynamic raylib links and copies
rem              beside the program, and through which a #run calls raylib
rem              (spec 7.6); it has no import library of its own, since rig
rem              makes one from the DLL's exports when it links (spec 10.6)
rem   modules\raylib\raylib.h, modules\raylib\LICENSE
rem              the release's src\raylib.h, which the module's bindings are
rem              written from (rig bindings, spec 10.10), and its zlib
rem              licence, byte for byte; both are committed, so running
rem              this again shows in git status only if the release changed
rem lib\ is git-ignored: a checkout runs this once to build and test raylib
rem programs, and the release workflow runs it before packing the archive,
rem which carries modules\ whole. Linux's twin is get_raylib.sh.
rem
rem What it compiles is what raylib's own src\Makefile compiles for the
rem desktop: its seven sources, rcore, rshapes, rtextures, rtext, rmodels,
rem raudio, and rglfw, which compiles GLFW in for Win32, with
rem PLATFORM_DESKTOP_GLFW and GRAPHICS_API_OPENGL_33, and the Makefile's
rem -std=c99, -fno-strict-aliasing and, for Windows, UNICODE, with these
rem differences:
rem   - no _GNU_SOURCE, which the Makefile defines on every system but
rem     Linux: it asks glibc for its extensions, and neither the UCRT's
rem     headers nor raylib's Windows code looks at it;
rem   - -O2 rather than its -O1, as Rig's runtime is compiled;
rem   - -w: raylib's warnings are raylib's to fix, not this build's;
rem   - no -g: Rig promises a library's own symbols, not its source lines;
rem   - -fms-runtime-lib=dll, which declares the C runtime's functions as
rem     ucrtbase.dll's, the Universal C Runtime every program imports (spec
rem     10.6), and -fno-stack-protector: the DLL is linked without
rem     rig_runtime.lib, whose stack protector a protected object would
rem     need (spec 10.6), and the static library is compiled as the DLL is.
rem The sources are compiled twice: as they are, for the static library,
rem and with BUILD_LIBTYPE_SHARED, which marks raylib's own functions
rem (RLAPI) __declspec(dllexport), for the DLL. clang compiles them against
rem the Windows SDK's and the UCRT's headers, which it finds itself, as any
rem library's C may be compiled (spec 10.6), so this needs Visual Studio's
rem C++ build tools as build.bat does (:find_msvc, below).
rem
rem Nothing of Visual Studio or the SDK is linked into either library: a
rem raylib program needs none of it (spec 10.6). The DLL is linked by
rem lld-link with no entry point and no default library against import
rem libraries made here, never the SDK's: those of ucrtbase.dll and
rem kernel32.dll from Rig's runtime\ucrtbase.def and runtime\kernel32.def,
rem as build.bat makes them, and those of the five system DLLs raylib calls,
rem opengl32 gdi32 winmm user32 shell32, from the names they export
rem (scripts\def_from_dll.ps1). A DLL imports only the DLLs it takes a name
rem from, so raylib.dll imports gdi32 winmm user32 shell32 ucrtbase
rem kernel32: GLFW loads opengl32.dll itself when a window opens. The one
rem other name it needs is _fltused, which clang's objects ask for when
rem they use floating point and Visual Studio's runtime would define: an
rem object of its own defines it, as the runner's test DLLs do. The DLL's
rem link has /lldignoreenv, as rig's own link does (src\link.cpp): without
rem it, lld-link adds the options in LINK before its command line's and
rem those in _LINK_ after them, as link.exe does, and looks for libraries
rem in LIB's directories, so a developer with one of them set, as a Visual
rem Studio prompt may have, would get another DLL, or one with Visual
rem Studio's libraries in it. lld-link /lib, which makes the static library
rem and the import libraries, reads neither LINK nor _LINK_, finds its
rem inputs, named by path, before it looks in LIB's directories, and takes
rem no /lldignoreenv (making an archive, it reads it as an input file's
rem name and fails).
rem
rem The work is done in .build\raylib, emptied first; the tarball is deleted
rem when the script ends, whether it succeeds or a step fails (cmd has no
rem trap, so a run interrupted with Ctrl+C can leave it in .build\raylib,
rem which the next run empties), and the libraries are moved into
rem modules\raylib\lib only once both are built, so a failure before then
rem leaves the ones there as they were. The DLL is moved first: a raylib
rem program, or a rig whose #run loaded it, holds it open, which stops its
rem move, and then nothing has changed either. Only a failure to move the
rem static library after it, which a link reading it at that moment would
rem cause, leaves the new DLL beside the old static library; running this
rem again mends it. The pinned clang and lld-link come from RIG_LLVM_DIR,
rem or else deps\llvm-windows, as the build's do.
rem
rem The version is pinned on purpose: changing it is a deliberate change to
rem this file, its checksum, get_raylib.sh, the module's bindings
rem (modules\raylib\README.md), modules\raylib\NOTICES and
rem third_party\README.md.
rem curl.exe, certutil and tar.exe ship with Windows 10 and later.

setlocal
cd /d "%~dp0\.."

set VERSION=6.2
set ARCHIVE=raylib-%VERSION%.tar.gz
set SHA256=df7a13129b1bec9e73a6962efff170beba310ee6eab8f94cd000b7316b4db5ee
set URL=https://github.com/raysan5/raylib/archive/refs/tags/%VERSION%.tar.gz
set SOURCES=rcore rshapes rtextures rtext rmodels raudio rglfw
set LLVM=%RIG_LLVM_DIR%
if "%LLVM%"=="" set LLVM=deps\llvm-windows
set DEST=modules\raylib\lib
set WORK=.build\raylib
set SRC=%WORK%\raylib-%VERSION%\src

rem (gotos, not ( ) blocks: %LLVM% may hold a parenthesis, as build.bat says.)
if not exist "%LLVM%\bin\clang++.exe" goto no_llvm
if not exist "%LLVM%\bin\lld-link.exe" goto no_llvm
rem Point clang at the newest Visual Studio with the C++ tools, as build.bat
rem does, unless a developer prompt already set it.
if not defined VCToolsInstallDir call :find_msvc || exit /b 1

if exist %WORK% rmdir /s /q %WORK% || goto failed
mkdir %WORK%\static %WORK%\shared || goto failed

echo downloading %URL%
curl.exe -fL -o %WORK%\%ARCHIVE% "%URL%" || goto failed
rem certutil prints the hash on its second line.
set ACTUAL=
for /f "skip=1 delims=" %%h in ('certutil -hashfile %WORK%\%ARCHIVE% SHA256') do if not defined ACTUAL set ACTUAL=%%h
set ACTUAL=%ACTUAL: =%
if /i not "%ACTUAL%"=="%SHA256%" goto bad_checksum
"%SystemRoot%\System32\tar.exe" -xf %WORK%\%ARCHIVE% -C %WORK% raylib-%VERSION%/src raylib-%VERSION%/LICENSE || goto failed

echo compiling raylib %VERSION%
set FLAGS=-x c --target=x86_64-pc-windows-msvc -std=c99 -O2 -fms-runtime-lib=dll -fno-stack-protector -fno-strict-aliasing -w -DPLATFORM_DESKTOP_GLFW -DGRAPHICS_API_OPENGL_33 -DUNICODE -I%SRC% -I%SRC%\external\glfw\include
set STATIC_OBJECTS=
set SHARED_OBJECTS=
for %%s in (%SOURCES%) do call :compile %%s static || goto failed
for %%s in (%SOURCES%) do call :compile %%s shared -DBUILD_LIBTYPE_SHARED || goto failed
echo int _fltused = 0x9875;> %WORK%\fltused.c
"%LLVM%\bin\clang++.exe" %FLAGS% -c %WORK%\fltused.c -o %WORK%\fltused.obj || goto failed

rem The import libraries the DLL is linked against.
set IMPORT_LIBRARIES=
for %%d in (opengl32 gdi32 winmm user32 shell32) do call :system_import_library %%d || goto failed
for %%d in (ucrtbase kernel32) do call :import_library runtime\%%d.def %%d || goto failed

"%LLVM%\bin\lld-link.exe" /lib /nologo /machine:x64 /out:%WORK%\raylib.lib %STATIC_OBJECTS% || goto failed
"%LLVM%\bin\lld-link.exe" /dll /noentry /nodefaultlib /noimplib /lldignoreenv /nologo /machine:x64 /out:%WORK%\raylib.dll %SHARED_OBJECTS% %WORK%\fltused.obj %IMPORT_LIBRARIES% || goto failed

if not exist %DEST% mkdir %DEST% || goto failed
move /y %WORK%\raylib.dll %DEST%\raylib.dll >nul || goto failed
move /y %WORK%\raylib.lib %DEST%\raylib.lib >nul || goto failed
copy /y %SRC%\raylib.h modules\raylib\raylib.h >nul || goto failed
copy /y %WORK%\raylib-%VERSION%\LICENSE modules\raylib\LICENSE >nul || goto failed
del %WORK%\%ARCHIVE%
echo raylib %VERSION% is in modules/raylib/lib
exit /b 0

rem call :compile NAME DIR [DEFINE] compiles src\NAME.c into .build\raylib\DIR,
rem with DEFINE if given, and adds the object to DIR's list.
:compile
"%LLVM%\bin\clang++.exe" %FLAGS% %3 -c %SRC%\%1.c -o %WORK%\%2\%1.obj || exit /b 1
if "%2"=="static" set STATIC_OBJECTS=%STATIC_OBJECTS% %WORK%\%2\%1.obj
if "%2"=="shared" set SHARED_OBJECTS=%SHARED_OBJECTS% %WORK%\%2\%1.obj
exit /b 0

rem call :system_import_library NAME makes NAME.lib from the names
rem System32's NAME.dll exports.
:system_import_library
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\def_from_dll.ps1 -Dll "%SystemRoot%\System32\%1.dll" -Out %WORK%\%1.def || exit /b 1
call :import_library %WORK%\%1.def %1
exit /b

rem call :import_library DEF NAME makes .build\raylib\NAME.lib from the .def
rem file DEF, and adds it to the DLL's import libraries.
:import_library
"%LLVM%\bin\lld-link.exe" /lib /nologo /machine:x64 /def:%1 /out:%WORK%\%2.lib || exit /b 1
set IMPORT_LIBRARIES=%IMPORT_LIBRARIES% %WORK%\%2.lib
exit /b 0

rem The twin of build.bat's :find_msvc: a change to one is a change to both.
:find_msvc
set VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe
if not exist "%VSWHERE%" goto no_msvc
set VS=
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VS=%%i
if not defined VS goto no_msvc
set /p MSVC_VERSION=<"%VS%\VC\Auxiliary\Build\Microsoft.VCToolsVersion.default.txt"
set VCToolsInstallDir=%VS%\VC\Tools\MSVC\%MSVC_VERSION%\
exit /b 0

:no_llvm
echo get_raylib.bat: clang or lld-link not found in %LLVM%; run scripts\get_llvm.bat first 1>&2
exit /b 1

:no_msvc
echo get_raylib.bat: Visual Studio with the C++ build tools wasn't found; install the Visual Studio Build Tools with the "Desktop development with C++" workload 1>&2
exit /b 1

:bad_checksum
echo get_raylib.bat: %ARCHIVE% doesn't match the pinned checksum 1>&2
goto failed

rem A step failed, having said why: the tarball goes, and nothing in
rem modules\raylib has changed unless the moves and copies above had begun.
:failed
if exist %WORK%\%ARCHIVE% del %WORK%\%ARCHIVE%
exit /b 1
