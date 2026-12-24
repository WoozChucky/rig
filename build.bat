@echo off
rem build.bat: builds Rig on Windows.
rem
rem   build.bat            a debug build (-O0)
rem   build.bat release    an optimised build (-O2)
rem
rem Unity build: each program is one translation unit (src\rig.cpp includes
rem every source file), so this script is the whole build system. LLVM comes
rem from scripts\get_llvm.bat, in deps\llvm-windows unless RIG_LLVM_DIR says
rem otherwise, and is linked statically. The compiler that builds Rig comes
rem from there too: the pinned release's clang++.exe, so every build, here or
rem on a release's runner, is made by the same clang whatever else is
rem installed. CXX names another compiler's program to try one
rem (set "CXX=C:\Program Files\LLVM\bin\clang++.exe"). Visual Studio, or its
rem Build Tools, is still needed to build Rig itself: clang compiles rig.exe
rem against its C and C++ runtime's and the Windows SDK's headers and
rem libraries and links it with its link.exe (:find_msvc, below). Rig's
rem runtime, which rig links into every program, is built here too (at the
rem end), freestanding, with none of that, so the programs rig builds need
rem nothing of Visual Studio's (spec 10.6). Beside rig.exe in bin\ it also
rem puts LLVM's linker and libclang, with clang's own headers in
rem bin\clang\include, which rig bindings reads C headers with (spec
rem 10.10): rig.exe is compiled against libclang's headers but never linked
rem with it, and loads it only for rig bindings.
rem
rem Every build is stamped with Rig's version, from the VERSION file, and
rem the commit it is built from, from git (:stamp, below; `rig version`
rem shows them). build.sh does the same.

setlocal
cd /d "%~dp0"

set LLVM=%RIG_LLVM_DIR%
if "%LLVM%"=="" set LLVM=deps\llvm-windows
set OPT=-O0
set BUILD=debug
if "%1"=="release" set OPT=-O2
if "%1"=="release" set BUILD=release

call :stamp || exit /b 1

rem (A goto, not a ( ) block: %LLVM% may hold a parenthesis, as in
rem "Program Files (x86)", which would end the block early.)
if not exist "%LLVM%\bin\llvm-config.exe" goto no_llvm

rem The compiler: CXX if set, else the pinned clang++.exe. CXX may be
rem given with quotes around it or without: they're taken off, and
rem "%CXX%" below puts them back. (That line is reached only when CXX is
rem set: %CXX:"=% of an unset CXX isn't empty.)
set PINNED_CXX=
if not defined CXX goto pinned_cxx
set "CXX=%CXX:"=%"
goto have_cxx
:pinned_cxx
set "CXX=%LLVM%\bin\clang++.exe"
set PINNED_CXX=1
:have_cxx
rem The pinned clang++.exe is looked for here, with CXX set too: it
rem compiles Rig's runtime whatever CXX says (at the end), so a missing one
rem stops the build now, not after the minutes of building Rig. A
rem deps\llvm-windows made before get_llvm.bat kept clang has LLVM but no
rem compiler.
if not exist "%LLVM%\bin\clang++.exe" goto no_clang
rem libclang, which build.bat puts beside rig.exe (below), and its headers,
rem which src\bindings.h includes, are looked for now too: a
rem deps\llvm-windows made before get_llvm.bat kept them has neither.
if not exist "%LLVM%\bin\libclang.dll" goto no_libclang
if not exist "%LLVM%\include\clang-c\Index.h" goto no_libclang
rem LLVM_MAJOR, 23: clang's resource directory, its headers', is
rem lib\clang\23.
set LLVM_MAJOR=
for /f "delims=." %%m in ('"%LLVM%\bin\llvm-config.exe" --version') do set LLVM_MAJOR=%%m
if not exist "%LLVM%\lib\clang\%LLVM_MAJOR%\include\stdarg.h" goto no_clang
rem Which compiler made this build, first in its log: "clang version 23.1.5
rem ...", the first line clang prints. A compiler that doesn't answer stops
rem here, with what it said on stderr left in place (for /f takes only its
rem stdout), since that names the cause, and a message naming where the
rem compiler came from: the pinned clang, or CXX. (for /f runs its command
rem with cmd /c, which takes the quotes off a command that starts with one
rem and holds a parenthesis, as a path may; starting it with call keeps
rem them.)
set CXX_VERSION=
for /f "delims=" %%v in ('call "%CXX%" --version') do if not defined CXX_VERSION set "CXX_VERSION=%%v"
if not defined CXX_VERSION goto bad_cxx
echo build.bat: %CXX%: %CXX_VERSION%

rem Progress: a unity build's compiles each take a while and print nothing
rem when they succeed, so each step says what it's doing as it starts
rem (:step, below), numbered against the STEPS there are, and the end says
rem how long it all took (:clock, below).
call :clock START
set STEP=0
set STEPS=5

rem clang finds Visual Studio's headers and libraries itself, but when another
rem product of the Visual Studio installer is newer (SQL Server Management
rem Studio, say) it can pick that one, which has no C++ tools. So unless a
rem developer prompt already set it, point clang at the newest installation
rem that has them, through VCToolsInstallDir.
if not defined VCToolsInstallDir call :find_msvc || exit /b 1

rem The LLVM components Rig uses: the IR (core), the optimiser's pipelines
rem (passes), run when a build asks to be optimised, and the x86 target that
rem turns it into object files. llvm-config names them (LLVMCore.lib, ...);
rem each becomes -lLLVMCore, found through -L, so a path with spaces works.
set LLVM_LIBS=
for /f "delims=" %%i in ('"%LLVM%\bin\llvm-config.exe" --link-static --libnames core passes target x86codegen x86asmparser x86desc x86info') do set LIBNAMES=%%i
for %%l in (%LIBNAMES%) do call set LLVM_LIBS=%%LLVM_LIBS%% -l%%~nl

rem The Windows libraries LLVM uses. llvm-config --system-libs also names
rem zlib, zstd and libxml2, which the release was built with but doesn't
rem ship: the parts of LLVM Rig links don't need libxml2, and
rem src\llvm_compression_stubs.cpp stands in for zlib and zstd. Then
rem WinHTTP, Windows' own HTTP client, rig's HTTPS for rig get and rig
rem fetch (spec 10.9): Windows compiles none of the mbedTLS that build.sh
rem builds into rig on Linux.
set SYSTEM_LIBS=-lpsapi -lshell32 -lole32 -luuid -ladvapi32 -lws2_32 -lntdll -lwinhttp

rem LLVM's release libraries are built against the static C runtime (/MT),
rem so Rig's compiler is too: mixing the two fails to link (LNK2038).
set FLAGS=-std=c++23 -fno-exceptions -fno-rtti -g %OPT% -Wall -Wextra -fms-runtime-lib=static -D_CRT_SECURE_NO_WARNINGS -I"%LLVM%\include" %STAMP%

rem A release's rig.exe records its PDB as rig.pdb alone
rem (/PDBALTPATH:%_PDB%, the PDB's file name), not by the path it was
rem built at, the runner's, which on another machine leads nowhere: a
rem debugger looks for rig.pdb beside rig.exe either way. A debug build
rem keeps the whole path, so a rig.exe copied out of bin\ still finds its
rem PDB. %% is one % in a batch file, so the linker gets %_PDB% as it is.
set RIG_LINK=
if "%1"=="release" set "RIG_LINK=-Wl,/PDBALTPATH:%%_PDB%%"

if not exist bin mkdir bin
rem An editor's rig lsp (Rig's VS Code extension) runs bin\rig.exe while
rem Rig is built with its folder open, and runs it again, by that path, for
rem each check it makes (rig lsp-check). Windows can't write over a running
rem program, though it can rename one. So the link writes the new rig to
rem .build\rig-new.exe, its PDB still bin\rig.pdb (/PDB), and only once it
rem has is the running rig.exe moved aside to .build\old, under a name of
rem its own, and the new one moved into its place. A compile that fails
rem leaves the old one there, and the editor's checks still run; only for
rem the moment between the two moves is there no bin\rig.exe. The old rig
rem lsp's checks then run the new rig, till the editor starts rig lsp anew
rem from it, a second or so later. The copies an earlier build moved aside
rem are deleted when they can be: one still running can't be, and stays
rem till a later build (del names it on stdout, and says why on stderr:
rem neither is shown).
if not exist .build\old mkdir .build\old
del /q .build\old\rig-*.exe >nul 2>nul
call :step "compiling rig, src\rig.cpp (the whole compiler)"
"%CXX%" %FLAGS% src\rig.cpp -L"%LLVM%\lib" %LLVM_LIBS% %SYSTEM_LIBS% %RIG_LINK% -Wl,/PDB:bin\rig.pdb -o .build\rig-new.exe || exit /b 1
if exist bin\rig.exe move /y bin\rig.exe .build\old\rig-%RANDOM%%RANDOM%.exe >nul || exit /b 1
move /y .build\rig-new.exe bin\rig.exe >nul || exit /b 1
rem The unit tests: the whole compiler again, with the tests and their own main.
call :step "compiling the unit tests, tests\unit\unit.cpp (the whole compiler again)"
"%CXX%" %FLAGS% tests\unit\unit.cpp -L"%LLVM%\lib" %LLVM_LIBS% %SYSTEM_LIBS% -o bin\unit-tests.exe || exit /b 1
rem The end-to-end tests' runner: no LLVM library, it only runs rig and its
rem programs; it reads libclang's file name from bindings.h, whose headers
rem (clang-c, llvm-config.h) it needs, as -I gives them.
call :step "compiling the test runner, tests\runner.cpp"
"%CXX%" %FLAGS% tests\runner.cpp -o bin\run-tests.exe || exit /b 1

rem Rig links programs with LLVM's lld-link, beside rig.exe (spec 10.6).
call :step "copying LLVM's linker, libclang and clang's headers into bin\"
copy /y "%LLVM%\bin\lld-link.exe" bin\lld-link.exe >nul || exit /b 1

rem rig bindings reads C headers with libclang, which it loads at run time
rem from beside rig.exe, libclang.dll, never linked (spec 10.10), and gives
rem it clang's own headers (stddef.h, stdarg.h...), the pinned release's
rem lib\clang\MAJOR\include, beside it too as clang\include, made again
rem each build so nothing of an older LLVM's stays.
copy /y "%LLVM%\bin\libclang.dll" bin\libclang.dll >nul || exit /b 1
if exist bin\clang rmdir /s /q bin\clang || exit /b 1
xcopy /e /i /q /y "%LLVM%\lib\clang\%LLVM_MAJOR%\include" bin\clang\include >nul || exit /b 1

rem Rig's runtime, beside rig.exe too, which rig links into every program
rem with the two import libraries below (spec 10.6): runtime\windows.c, the
rem start-up, with the printf and scanf families' options it sets and the
rem C objects' initialisers it runs, the stack probe and C's exit handlers;
rem runtime\windows_stdio.c, the printf family; runtime\windows_wide.c, what
rem C that chooses how a wide format reads strings asks the linker for,
rem compiled once for each choice, into an object of its own;
rem runtime\windows_gs.c, the stack protector that C compiled with /GS
rem calls, compiled once for each of its parts, the macro naming the part,
rem into objects of their own, as vcruntime.lib keeps them, so that a link
rem takes only the parts it needs and C may bring its own cookie; and
rem runtime\windows_tls.c, the thread-local storage that C with
rem _Thread_local variables needs, an object of its own too. The last two
rem files' objects need nothing of the start-up's, which names main, so a
rem DLL can take them.
rem Always compiled by the pinned clang, whatever CXX says, so that every
rem rig links programs with the same runtime, and at -O2 without -g in both
rem kinds of build: it has no source on a user's machine to step through,
rem as Visual Studio's own libraries have none. As C, freestanding: no
rem header, no C runtime of its own (it is the C runtime's static part), no
rem builtin turned into a call of the C library's, and no stack protector
rem of its own: __security_init_cookie changes the cookie while the
rem start-up's frame, and its own, are live, so no frame of the runtime's
rem may hold a copy of it. windows.c and windows_gs.c's parts alone also
rem have unwind information for each function
rem (-fasynchronous-unwind-tables): the first calls C's destructors, and an
rem exception in one passes its frame on the way to the start-up's filter;
rem the second's handlers run while an exception is dispatched, and an
rem unwind that starts under one goes through its frame, as a debugger's
rem walk of the stack does.
rem lld-link /lib, LLVM's lib.exe, puts the objects into a static library,
rem whose members a link takes only when it needs them.
call :step "compiling Rig's runtime and its import libraries"
if not exist .build\runtime mkdir .build\runtime
set RUNTIME_FLAGS=-x c --target=x86_64-pc-windows-msvc -std=c17 -ffreestanding -fno-builtin -nostdinc -fno-stack-protector -O2 -Wall -Wextra
"%LLVM%\bin\clang++.exe" %RUNTIME_FLAGS% -fasynchronous-unwind-tables -c runtime\windows.c -o .build\runtime\windows.obj || exit /b 1
"%LLVM%\bin\clang++.exe" %RUNTIME_FLAGS% -c runtime\windows_stdio.c -o .build\runtime\windows_stdio.obj || exit /b 1
"%LLVM%\bin\clang++.exe" %RUNTIME_FLAGS% -DRIG_WIDE_ISO -c runtime\windows_wide.c -o .build\runtime\windows_wide_iso.obj || exit /b 1
"%LLVM%\bin\clang++.exe" %RUNTIME_FLAGS% -DRIG_WIDE_LEGACY -c runtime\windows_wide.c -o .build\runtime\windows_wide_legacy.obj || exit /b 1
"%LLVM%\bin\clang++.exe" %RUNTIME_FLAGS% -fasynchronous-unwind-tables -DRIG_GS_COOKIE -c runtime\windows_gs.c -o .build\runtime\windows_gs_cookie.obj || exit /b 1
"%LLVM%\bin\clang++.exe" %RUNTIME_FLAGS% -fasynchronous-unwind-tables -DRIG_GS_LOAD_CONFIG -c runtime\windows_gs.c -o .build\runtime\windows_gs_load_config.obj || exit /b 1
"%LLVM%\bin\clang++.exe" %RUNTIME_FLAGS% -fasynchronous-unwind-tables -DRIG_GS_INIT -c runtime\windows_gs.c -o .build\runtime\windows_gs_init.obj || exit /b 1
"%LLVM%\bin\clang++.exe" %RUNTIME_FLAGS% -fasynchronous-unwind-tables -DRIG_GS_CHECK -c runtime\windows_gs.c -o .build\runtime\windows_gs_check.obj || exit /b 1
"%LLVM%\bin\clang++.exe" %RUNTIME_FLAGS% -fasynchronous-unwind-tables -DRIG_GS_HANDLERS -c runtime\windows_gs.c -o .build\runtime\windows_gs_handlers.obj || exit /b 1
"%LLVM%\bin\clang++.exe" %RUNTIME_FLAGS% -fasynchronous-unwind-tables -DRIG_GS_RANGE -c runtime\windows_gs.c -o .build\runtime\windows_gs_range.obj || exit /b 1
"%LLVM%\bin\clang++.exe" %RUNTIME_FLAGS% -c runtime\windows_tls.c -o .build\runtime\windows_tls.obj || exit /b 1
"%LLVM%\bin\lld-link.exe" /lib /nologo /out:bin\rig_runtime.lib .build\runtime\windows.obj .build\runtime\windows_stdio.obj .build\runtime\windows_wide_iso.obj .build\runtime\windows_wide_legacy.obj .build\runtime\windows_gs_cookie.obj .build\runtime\windows_gs_load_config.obj .build\runtime\windows_gs_init.obj .build\runtime\windows_gs_check.obj .build\runtime\windows_gs_handlers.obj .build\runtime\windows_gs_range.obj .build\runtime\windows_tls.obj || exit /b 1
rem The import libraries of the two DLLs every program imports, the
rem Universal C Runtime's ucrtbase.dll and kernel32.dll: what tells the
rem linker which DLL each of their names comes from. Made from the names
rem they export, runtime\ucrtbase.def and runtime\kernel32.def (made by
rem scripts\def_from_dll.ps1), in place of the Windows SDK's.
"%LLVM%\bin\lld-link.exe" /lib /nologo /machine:x64 /def:runtime\ucrtbase.def /out:bin\ucrtbase.lib || exit /b 1
"%LLVM%\bin\lld-link.exe" /lib /nologo /machine:x64 /def:runtime\kernel32.def /out:bin\kernel32.lib || exit /b 1

rem How long it took, in whole seconds, from the two clocks; a build that
rem ran past midnight has a day added back.
call :clock END
set /a ELAPSED=(END-START)/100
if %ELAPSED% lss 0 set /a ELAPSED+=86400
set /a ELAPSED_MINUTES=ELAPSED/60
set /a ELAPSED_SECONDS=ELAPSED%%60
if %ELAPSED_SECONDS% lss 10 set ELAPSED_SECONDS=0%ELAPSED_SECONDS%
echo build.bat: built Rig (%BUILD%) in %ELAPSED_MINUTES%m%ELAPSED_SECONDS%s
exit /b 0

rem call :step "WHAT" says the next step is starting: build.bat: [2/5] WHAT.
:step
set /a STEP+=1
echo build.bat: [%STEP%/%STEPS%] %~1
exit /b 0

rem call :clock NAME sets NAME to the time of day in hundredths of a
rem second, from %TIME%: 9:05:03.27, or 09:05:03,27 where the decimal mark
rem is a comma. The space before a one-digit hour becomes a 0, so each
rem field is two digits, and 1HH-100 reads one with a leading 0 as decimal
rem (set /a reads 08 as a bad octal number).
:clock
set "CLOCK=%TIME: =0%"
for /f "tokens=1-4 delims=:.," %%a in ("%CLOCK%") do set /a "%1=(((1%%a-100)*60+(1%%b-100))*60+(1%%c-100))*100+(1%%d-100)"
exit /b 0

rem call :stamp sets STAMP, the defines that stamp the build (src\version.h):
rem   RIG_VERSION        VERSION's one line, three numbers: 0.1.0
rem   RIG_COMMIT         the commit's full hash, from git rev-parse HEAD
rem   RIG_COMMIT_DIRTY   1 when git status lists a changed tracked file
rem                      (untracked files don't make a build dirty), else 0
rem   RIG_COMMIT_DATE    the commit's date, not the build's, so building the
rem                      same commit again gives the same compiler: 2026-11-13
rem   RIG_BUILD          debug or release
rem Without git on the PATH, or outside a checkout (no .git here: a source
rem archive), the commit and its date are "unknown" and the build isn't
rem dirty. (.git is a directory in a clone and a file in a worktree; asking
rem for it here keeps git from finding some other repository above this
rem one.) The strings reach clang as -DNAME=\"VALUE\", which its command
rem line reads as NAME="VALUE": a C string literal.
:stamp
if not exist VERSION goto no_version
set VERSION_NUMBER=
set /p VERSION_NUMBER=<VERSION
echo %VERSION_NUMBER%| findstr /r /x "[0-9][0-9]*\.[0-9][0-9]*\.[0-9][0-9]*" >nul || goto bad_version
set COMMIT=unknown
set COMMIT_DATE=unknown
set DIRTY=0
rem In for /f's command, ^ keeps = and > from being read by the for itself.
if exist .git for /f "delims=" %%i in ('git rev-parse --verify -q HEAD 2^>nul') do set COMMIT=%%i
if "%COMMIT%"=="unknown" goto stamp_defines
for /f "delims=" %%i in ('git log -1 --format^=%%cs 2^>nul') do set COMMIT_DATE=%%i
for /f "delims=" %%i in ('git --no-optional-locks status --porcelain --untracked-files^=no 2^>nul') do set DIRTY=1
:stamp_defines
set STAMP=-DRIG_VERSION=\"%VERSION_NUMBER%\" -DRIG_COMMIT=\"%COMMIT%\" -DRIG_COMMIT_DIRTY=%DIRTY% -DRIG_COMMIT_DATE=\"%COMMIT_DATE%\" -DRIG_BUILD=\"%BUILD%\"
exit /b 0

:no_version
echo build.bat: VERSION is missing; it holds Rig's version, such as 0.1.0 1>&2
exit /b 1

:bad_version
echo build.bat: VERSION holds "%VERSION_NUMBER%", not a version such as 0.1.0 1>&2
exit /b 1

rem scripts\get_raylib.bat has a copy, its twin: a change to one is a change
rem to both.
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
echo build.bat: LLVM not found in %LLVM%; run scripts\get_llvm.bat first 1>&2
exit /b 1

:no_clang
echo build.bat: clang not found in %LLVM%; run scripts\get_llvm.bat again 1>&2
exit /b 1

:no_libclang
echo build.bat: libclang not found in %LLVM%; run scripts\get_llvm.bat again 1>&2
exit /b 1

:bad_cxx
if defined PINNED_CXX goto bad_pinned_cxx
echo build.bat: CXX=%CXX% failed to run (above); name a C++ compiler in CXX, or unset it to use the pinned clang 1>&2
exit /b 1

:bad_pinned_cxx
echo build.bat: the pinned clang, %CXX%, failed to run (above); run scripts\get_llvm.bat again 1>&2
exit /b 1

:no_msvc
echo build.bat: Visual Studio with the C++ build tools wasn't found; install the Visual Studio Build Tools with the "Desktop development with C++" workload 1>&2
exit /b 1
