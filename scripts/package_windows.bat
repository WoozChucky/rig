@echo off
rem package_windows.bat: builds the release rig.exe and packs it for a
rem release, as dist\rig-windows-x64.zip, with rig.exe's debug information
rem beside it, as dist\rig-windows-x64-debug.zip. The release workflow runs
rem it on a Windows runner; so can anyone.
rem
rem The archive holds, at its top level (no folder around them):
rem   rig.exe        the compiler, an optimised build (build.bat release)
rem   lld-link.exe   LLVM's linker, which rig runs from its own folder (spec
rem                  10.6): without it rig can't link a program
rem   rig_runtime.lib, ucrtbase.lib, kernel32.lib
rem                  Rig's runtime and the import libraries of ucrtbase.dll
rem                  and kernel32.dll, which rig links every program with
rem                  from its own folder (spec 10.6), in place of Visual
rem                  Studio's libraries
rem   libclang.dll   clang's C API, which rig bindings loads from rig's own
rem                  folder (spec 10.10); no other command needs it
rem   clang\include\ clang's own headers (stddef.h, stdarg.h...), which rig
rem                  bindings gives libclang
rem   modules\       the modules that ship with rig (Preload, Basic,
rem                  Compiler, Testing, Network, Encoding, Dynamic, Threads,
rem                  raylib), which rig finds in modules\ beside rig.exe
rem                  (spec 2.14); raylib's (spec 10.11) holds its
rem                  libraries, raylib.lib and raylib.dll, which
rem                  scripts\get_raylib.bat builds into modules\raylib\lib
rem                  (git-ignored), with raylib.h, raylib's zlib
rem                  licence, LICENSE, and the notices of the code it
rem                  bundles, NOTICES
rem   LICENSE, README.md
rem   LICENSE-LLVM.txt, LICENSE-LLD.txt, LICENSE-CLANG.txt
rem                  the licences of LLVM, which rig.exe links statically,
rem                  of lld-link.exe, and of libclang and clang's headers
rem                  (third_party\README.md)
rem   LICENSE-LLVM-THIRD-PARTY.txt
rem                  the notices of the code by others in LLVM's own source
rem                  tree that rig.exe, lld-link.exe and libclang.dll are
rem                  built with, such as its regular expressions and xxHash
rem                  (third_party\README.md)
rem   LICENSE-ZSTD.txt, LICENSE-ZLIB.txt
rem                  the licences of zstd 1.5.7 and zlib 1.3.2, which LLVM's
rem                  release builds of libclang.dll and lld-link.exe link
rem                  statically (third_party\README.md)
rem   LICENSE-LIBXML2.txt
rem                  the licence of libxml2 2.9.12, which LLVM's release
rem                  build of lld-link.exe links statically, with the
rem                  notices of its files that carry their own
rem                  (third_party\README.md)
rem rig.exe has nothing to strip: its debug information is in bin\rig.pdb,
rem which the archive doesn't hold, and lld-link.exe has no symbol table.
rem
rem The debug zip holds rig.pdb alone, at its top level: bin\rig.pdb, the
rem debug information the linker wrote with the packed rig.exe. Unpacked
rem beside rig.exe, as in %LOCALAPPDATA%\Programs\rig, it is what Visual
rem Studio, WinDbg and cdb read for rig.exe's source lines and names when
rem they run rig.exe or attach to it: they look for rig.pdb, the name
rem rig.exe records (build.bat), in rig.exe's folder, and take it because
rem its GUID is the one rig.exe holds. For a crash dump, or rig.exe opened
rem as an image (cdb -z), they don't look there: add the folder to the
rem symbol path (cdb -y FOLDER, or .sympath+ FOLDER and then .reload).
rem
rem Then it checks the archive as someone downloading it would use it: it
rem unpacks it into a temporary folder, checks that LICENSE-LIBXML2.txt and
rem LICENSE-LLVM-THIRD-PARTY.txt are there and not empty, and that the debug
rem zip's rig.pdb is bin\rig.pdb, byte for byte, and, with the rig.exe it
rem holds, as package_linux.sh does,
rem   - builds tests\run\hello.rig, runs the program and compares what it
rem     prints with tests\run\hello.out;
rem   - builds a copy of tests\build\load_across_files, a build program,
rem     which imports the Compiler module, as rig build try\build.rig, runs
rem     the game it makes and compares what it prints with game.out;
rem   - builds tests\run\basic_string.rig, which imports Basic, runs it and
rem     compares what it prints with basic_string.out;
rem   - runs rig test on tests\test\pass\main.rig, whose tests import
rem     Testing and Basic, and compares what it prints with expected.out;
rem   - runs rig test on tests\network\readme_example.rig, the echo server
rem     of Network's README against its clients over the loopback, which
rem     imports Network and links ws2_32, and must pass (its output isn't
rem     compared: rig test's report is checked above);
rem   - writes the bindings of tests\bindings\resource_headers\header.h with
rem     rig bindings, which loads the archive's libclang.dll and reads clang's
rem     headers in its clang\include, and looks for ok's line in them;
rem   - builds tests\raylib\colors.rig, which imports raylib and Basic,
rem     twice, statically and with --dynamic raylib, the second with
rem     raylib.dll copied beside it, runs both and compares what each prints
rem     with colors.out: its #run calls raylib through the archive's
rem     raylib.dll while compiling, either way.
rem Every program imports Preload without asking, hello too, so every build
rem here finds the archive's modules\, beside its rig.exe: Preload in each,
rem Compiler, Basic, Testing, Network and raylib in theirs.
rem
rem It refuses to pack, before building anything, without raylib's two
rem libraries in modules\raylib\lib (run scripts\get_raylib.bat first).
rem
rem The zip is written and read with the tar.exe that ships with Windows 10
rem and later, by its full path (Git's GNU tar, which may come first on the
rem PATH, can't write zip files). Programs are run by their paths
rem (.\rig.exe): cmd may be set not to look for them in the current folder
rem (NoDefaultCurrentDirectoryInExePath).

setlocal
cd /d "%~dp0\.."
set "ROOT=%CD%"
set "ARCHIVE=dist\rig-windows-x64.zip"
set "DEBUG_ARCHIVE=dist\rig-windows-x64-debug.zip"
set "TAR=%SystemRoot%\System32\tar.exe"
set "STAGE=%TEMP%\rig-package-%RANDOM%%RANDOM%"

if not exist "%TAR%" (
    echo package_windows.bat: %TAR% is missing; it ships with Windows 10 version 1803 and later 1>&2
    exit /b 1
)
for %%f in (raylib.lib raylib.dll) do if not exist "modules\raylib\lib\%%f" (
    echo package_windows.bat: modules\raylib\lib has no %%f; run scripts\get_raylib.bat first 1>&2
    exit /b 1
)

call "%ROOT%\build.bat" release || exit /b 1
bin\rig.exe version || exit /b 1

mkdir "%STAGE%\pack" "%STAGE%\check" "%STAGE%\debug" || exit /b 1
for %%f in (bin\rig.exe bin\lld-link.exe bin\rig_runtime.lib bin\ucrtbase.lib bin\kernel32.lib bin\libclang.dll LICENSE README.md) do copy /y "%%f" "%STAGE%\pack\" >nul || goto failed
xcopy /e /i /q /y modules "%STAGE%\pack\modules" >nul || goto failed
xcopy /e /i /q /y bin\clang "%STAGE%\pack\clang" >nul || goto failed
copy /y third_party\llvm\LICENSE.TXT "%STAGE%\pack\LICENSE-LLVM.txt" >nul || goto failed
copy /y third_party\lld\LICENSE.TXT "%STAGE%\pack\LICENSE-LLD.txt" >nul || goto failed
copy /y third_party\clang\LICENSE.TXT "%STAGE%\pack\LICENSE-CLANG.txt" >nul || goto failed
copy /y third_party\llvm\THIRD-PARTY.TXT "%STAGE%\pack\LICENSE-LLVM-THIRD-PARTY.txt" >nul || goto failed
copy /y third_party\zstd\1.5.7\LICENSE "%STAGE%\pack\LICENSE-ZSTD.txt" >nul || goto failed
copy /y third_party\zlib\LICENSE "%STAGE%\pack\LICENSE-ZLIB.txt" >nul || goto failed
copy /y third_party\libxml2\2.9.12\LICENSE "%STAGE%\pack\LICENSE-LIBXML2.txt" >nul || goto failed

if not exist dist mkdir dist
rem Neither zip is left from an earlier run: both are written anew.
if exist "%ARCHIVE%" del "%ARCHIVE%"
if exist "%DEBUG_ARCHIVE%" del "%DEBUG_ARCHIVE%"
"%TAR%" --format zip -cf "%ARCHIVE%" -C "%STAGE%\pack" rig.exe lld-link.exe rig_runtime.lib ucrtbase.lib kernel32.lib libclang.dll clang modules LICENSE README.md LICENSE-LLVM.txt LICENSE-LLD.txt LICENSE-CLANG.txt LICENSE-LLVM-THIRD-PARTY.txt LICENSE-ZSTD.txt LICENSE-ZLIB.txt LICENSE-LIBXML2.txt || goto failed
"%TAR%" --format zip -cf "%DEBUG_ARCHIVE%" -C bin rig.pdb || goto failed

"%TAR%" -xf "%ARCHIVE%" -C "%STAGE%\check" || goto failed
rem libxml2's notice, which lld-link.exe's static copy asks for, and those
rem of the code by others in LLVM's tree: there, and not empty.
call :notice LICENSE-LIBXML2.txt || goto failed
call :notice LICENSE-LLVM-THIRD-PARTY.txt || goto failed
rem The debug zip, unpacked into a folder of its own: its rig.pdb must be
rem bin\rig.pdb, byte for byte, the one the linker wrote with this rig.exe,
rem whose name and GUID rig.exe holds. fc /b says why it differs, at
rem length, so its output is dropped.
"%TAR%" -xf "%DEBUG_ARCHIVE%" -C "%STAGE%\debug" || goto failed
"%SystemRoot%\System32\fc.exe" /b bin\rig.pdb "%STAGE%\debug\rig.pdb" >nul || (
    echo package_windows.bat: the debug zip's rig.pdb isn't bin\rig.pdb 1>&2
    goto failed
)
pushd "%STAGE%\check"
.\rig.exe build "%ROOT%\tests\run\hello.rig" -o hello.exe && .\hello.exe > hello.txt
set STATUS=%ERRORLEVEL%
popd
if not "%STATUS%"=="0" goto failed
rem fc /l compares the two line by line, whatever their line endings: the
rem program's C runtime writes \r\n, and hello.out is checked out with \n.
"%SystemRoot%\System32\fc.exe" /l "%ROOT%\tests\run\hello.out" "%STAGE%\check\hello.txt" >nul || (
    echo package_windows.bat: the packed rig.exe's hello doesn't print tests\run\hello.out 1>&2
    goto failed
)

rem The build program, built from the folder above it, as the runner's fixed
rem case does: its files and its game are relative to try\.
xcopy /e /i /q /y "%ROOT%\tests\build\load_across_files" "%STAGE%\check\try" >nul || goto failed
pushd "%STAGE%\check"
.\rig.exe build try\build.rig && .\try\game.exe > game.txt
set STATUS=%ERRORLEVEL%
popd
if not "%STATUS%"=="0" (
    echo package_windows.bat: the packed rig.exe couldn't build and run tests\build\load_across_files 1>&2
    goto failed
)
"%SystemRoot%\System32\fc.exe" /l "%ROOT%\tests\build\load_across_files\game.out" "%STAGE%\check\game.txt" >nul || (
    echo package_windows.bat: the packed rig.exe's build program makes a game that doesn't print tests\build\load_across_files\game.out 1>&2
    goto failed
)

pushd "%STAGE%\check"
.\rig.exe build "%ROOT%\tests\run\basic_string.rig" -o basic.exe && .\basic.exe > basic.txt
set STATUS=%ERRORLEVEL%
popd
if not "%STATUS%"=="0" (
    echo package_windows.bat: the packed rig.exe couldn't build and run tests\run\basic_string.rig 1>&2
    goto failed
)
"%SystemRoot%\System32\fc.exe" /l "%ROOT%\tests\run\basic_string.out" "%STAGE%\check\basic.txt" >nul || (
    echo package_windows.bat: the packed rig.exe's basic_string doesn't print tests\run\basic_string.out 1>&2
    goto failed
)

rem rig test, with the archive's Testing: the test program is built into
rem .build and run there.
pushd "%STAGE%\check"
.\rig.exe test "%ROOT%\tests\test\pass\main.rig" > tested.txt
set STATUS=%ERRORLEVEL%
popd
if not "%STATUS%"=="0" (
    echo package_windows.bat: the packed rig.exe couldn't test tests\test\pass\main.rig 1>&2
    goto failed
)
"%SystemRoot%\System32\fc.exe" /l "%ROOT%\tests\test\pass\expected.out" "%STAGE%\check\tested.txt" >nul || (
    echo package_windows.bat: the packed rig.exe's rig test of tests\test\pass\main.rig doesn't print its expected.out 1>&2
    goto failed
)

rem A Network program, from the archive's modules\Network: the README's
rem echo server and its clients, over the loopback alone.
pushd "%STAGE%\check"
.\rig.exe test "%ROOT%\tests\network\readme_example.rig" > network.txt
set STATUS=%ERRORLEVEL%
popd
if not "%STATUS%"=="0" (
    echo package_windows.bat: the packed rig.exe couldn't test tests\network\readme_example.rig 1>&2
    goto failed
)

rem rig bindings, with the archive's libclang and clang's headers beside
rem its rig.exe, and no system header (-nostdlibinc): ok's line must be
rem among what it writes. findstr's /x and /e never match at a line break
rem without a \r before it, which rig bindings doesn't write, so the line is
rem matched from its start (/b), the ; it ends with included.
pushd "%STAGE%\check"
.\rig.exe bindings "%ROOT%\tests\bindings\resource_headers\header.h" -o b.rig --library b -- -nostdlibinc
set STATUS=%ERRORLEVEL%
popd
if not "%STATUS%"=="0" (
    echo package_windows.bat: the packed rig.exe couldn't write the bindings of tests\bindings\resource_headers\header.h 1>&2
    goto failed
)
"%SystemRoot%\System32\findstr.exe" /l /b /c:"ok :: (flag: bool, format: *u8, ..) -> s32 #foreign b;" "%STAGE%\check\b.rig" >nul || (
    echo package_windows.bat: the packed rig.exe's bindings of tests\bindings\resource_headers\header.h have no ok 1>&2
    goto failed
)

rem A raylib program, from the archive's modules\raylib, linked statically
rem and dynamically, each into a folder of its own, made first, as rig
rem build writes into an existing one only. The dynamic one's must hold the
rem copy of raylib.dll, which Windows finds beside the program.
mkdir "%STAGE%\check\static" "%STAGE%\check\dynamic" || goto failed
call :colors static || goto failed
call :colors dynamic "--dynamic raylib" || goto failed
if not exist "%STAGE%\check\dynamic\raylib.dll" (
    echo package_windows.bat: the packed rig.exe's --dynamic raylib didn't copy raylib.dll beside colors.exe 1>&2
    goto failed
)

rmdir /s /q "%STAGE%"
echo package_windows.bat: wrote %ARCHIVE%
echo package_windows.bat: wrote %DEBUG_ARCHIVE%
exit /b 0

:failed
rmdir /s /q "%STAGE%" 2>nul
echo package_windows.bat: packing or checking %ARCHIVE% and %DEBUG_ARCHIVE% failed 1>&2
exit /b 1

rem :notice NAME: 0 if the check's NAME is there and not empty; else 1,
rem having said so. if exist alone doesn't see an empty file, so its size
rem is read too, as for's %%~z gives it, and stays 0 for a file that isn't
rem there.
:notice
set "SIZE=0"
for %%A in ("%STAGE%\check\%~1") do if exist "%%~A" set "SIZE=%%~zA"
if "%SIZE%"=="0" (
    echo package_windows.bat: the archive has no %~1 1>&2
    exit /b 1
)
exit /b 0

rem :colors LINK [OPTIONS]: builds tests\raylib\colors.rig with the packed
rem rig.exe, and OPTIONS, into the check's LINK folder, runs it and compares
rem what it prints with colors.out; 1, having said why, if any of it fails.
:colors
pushd "%STAGE%\check"
.\rig.exe build "%ROOT%\tests\raylib\colors.rig" -o %1\colors.exe %~2 && .\%1\colors.exe > %1\colors.txt
set STATUS=%ERRORLEVEL%
popd
if not "%STATUS%"=="0" (
    echo package_windows.bat: the packed rig.exe couldn't build and run tests\raylib\colors.rig ^(%1^) 1>&2
    exit /b 1
)
"%SystemRoot%\System32\fc.exe" /l "%ROOT%\tests\raylib\colors.out" "%STAGE%\check\%1\colors.txt" >nul || (
    echo package_windows.bat: the packed rig.exe's colors ^(%1^) doesn't print tests\raylib\colors.out 1>&2
    exit /b 1
)
exit /b 0
