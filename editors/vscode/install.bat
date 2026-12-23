@echo off
rem install.bat: installs Rig's VS Code extension.
rem
rem VS Code installs extensions from a .vsix: a zip holding a manifest,
rem [Content_Types].xml and the extension's files under extension\. This
rem script first bundles the extension: `npm ci` installs its packages
rem exactly as package-lock.json has them (npm downloads them, or takes them
rem from its cache), and `npm run bundle` writes out\extension.js and its
rem notices (bundle.js). It then lays the files out in a temporary folder,
rem zips them with the tar.exe that ships with Windows 10 and later (it
rem writes zip files too; called by its full path, since Git's or MSYS2's
rem GNU tar may come first on the PATH and can't), and hands the result to
rem `code --install-extension`.
rem
rem Any arguments go to `code` first, e.g. install.bat --profile Rig.
rem Run it again after changing the extension; --force replaces the old copy.
rem It installs for Windows windows; in WSL, install.sh installs for WSL
rem windows, where the extension runs in them.

setlocal
set "HERE=%~dp0"
set "STAGE=%TEMP%\rig-vsix-%RANDOM%%RANDOM%"
set "VSIX=%STAGE%.vsix"
set "TAR=%SystemRoot%\System32\tar.exe"

rem The extension's files, from this folder: what the .vsix holds under
rem extension\. install.sh has the same list, and test\check.js checks the
rem two agree and hold every file package.json names. The code is out\, the
rem bundle: the .js files of this folder are in it, with the npm packages
rem they require.
set "FILES=package.json language-configuration.json language-configuration-hash.json README.md out\extension.js out\THIRD-PARTY-NOTICES.txt syntaxes\rig.tmLanguage.json syntaxes\rig-lock.tmLanguage.json syntaxes\rig-options.tmLanguage.json snippets\rig.json"

if not exist "%TAR%" (
    echo install.bat: %TAR% is missing; it ships with Windows 10 version 1803 and later. 1>&2
    exit /b 1
)

where code >nul 2>nul || (
    echo install.bat: 'code' isn't on the PATH. In VS Code, run "Shell Command: Install 'code' command in PATH", or reinstall VS Code with "Add to PATH" ticked. 1>&2
    exit /b 1
)

where npm >nul 2>nul || (
    echo install.bat: npm ^(Node.js 20 or later^) is needed to bundle the extension; install Node.js 1>&2
    exit /b 1
)

rem Progress: npm and the rest print little or nothing while they work, so
rem each step says what it's doing as it starts (:step, below), numbered
rem against the STEPS there are.
set STEP=0
set STEPS=4

rem The bundle, from the lockfile, every time. npm is a batch file
rem (npm.cmd): without `call`, this script would end with it. pushd and
rem popd keep the caller's folder.
pushd "%HERE%" || exit /b 1
call :step "installing the extension's npm packages (npm ci)"
call npm ci --no-audit --no-fund --loglevel=error || goto npmfailed
call :step "bundling the extension (npm run bundle)"
call npm run bundle || goto npmfailed
popd

call :step "packing the .vsix"
mkdir "%STAGE%\extension" || exit /b 1
copy /y "%HERE%vsix\[Content_Types].xml" "%STAGE%\" >nul || goto failed
copy /y "%HERE%vsix\extension.vsixmanifest" "%STAGE%\" >nul || goto failed
for %%f in (%FILES%) do call :pack "%%f" || goto failed

"%TAR%" --format zip -cf "%VSIX%" -C "%STAGE%" "[Content_Types].xml" extension.vsixmanifest extension || goto failed
call :step "installing it into VS Code (code --install-extension)"
call code %* --install-extension "%VSIX%" --force || goto failed

rmdir /s /q "%STAGE%"
del "%VSIX%"
echo Installed. Reload VS Code's windows (Developer: Reload Window) to use it.
exit /b 0

:failed
rmdir /s /q "%STAGE%" 2>nul
del "%VSIX%" 2>nul
echo install.bat: installing the extension failed 1>&2
exit /b 1

rem npm said why; nothing is staged yet.
:npmfailed
popd
echo install.bat: bundling the extension failed 1>&2
exit /b 1

rem call :step "WHAT" says the next step is starting: install.bat: [2/4] WHAT.
:step
set /a STEP+=1
echo install.bat: [%STEP%/%STEPS%] %~1
exit /b 0

rem call :pack FILE copies one of the extension's files (a path from this
rem folder) into the stage's extension\, making its folder first: %%~dpg is
rem the drive and folder of the destination %%g.
:pack
for %%g in ("%STAGE%\extension\%~1") do if not exist "%%~dpg" mkdir "%%~dpg" || exit /b 1
copy /y "%HERE%%~1" "%STAGE%\extension\%~1" >nul || exit /b 1
exit /b 0
