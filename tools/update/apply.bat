@echo off
rem The updater: the game copies this to update\apply.bat and starts it there (arguments: the game's
rem process id and the version). The copy is safe to delete.
setlocal
rem some programs start others with NoDefaultCurrentDirectoryInExePath set: commands are then not
rem looked for in this folder, so everything here is called with its path
set NoDefaultCurrentDirectoryInExePath=
cd /d "%~dp0.."
title Dragon Quest IX - updating to %2
echo Updating Dragon Quest IX to %2.
echo Waiting for the game to close...
powershell -NoProfile -Command "try { Wait-Process -Id %1 -Timeout 120 -ErrorAction Stop } catch {}"
echo.
echo == Keeping a copy of the current version in update\previous
if exist update\previous rmdir /s /q update\previous
robocopy . update\previous /E /NFL /NDL /NJH /NJS /NP /XD game build rom extras update bookmarks reports release .git >nul
if errorlevel 8 goto fail
echo == Unpacking the new version
if exist update\new rmdir /s /q update\new
mkdir update\new
tar -xf update\download.zip -C update\new
if errorlevel 1 goto fail
set "SRC="
for /d %%d in (update\new\*) do if not defined SRC set "SRC=%%d"
if not defined SRC goto fail
if not exist "%SRC%\BUILD.bat" goto fail
robocopy "%SRC%" . /E /NFL /NDL /NJH /NJS /NP >nul
if errorlevel 8 goto fail
rem the code folders exactly as in the new version: a file an older version doesn't have (going back
rem from a nightly to stable) would otherwise stay and be built with it, and stop the build
for %%d in (runtime tools tests recomp third_party) do if exist "%SRC%\%%d" (
    robocopy "%SRC%\%%d" "%%d" /MIR /XF research-key.txt /NFL /NDL /NJH /NJS /NP >nul
    if errorlevel 8 goto fail
)
rmdir /s /q update\new
echo == Building the game again from your ROM (this can take a while)
set DQIX_NOPAUSE=1
call .\BUILD.bat
if errorlevel 1 goto buildfail
del update\download.zip >nul 2>&1
echo.
echo Done: Dragon Quest IX %2. Starting the game...
start "" "game\dqix.exe"
exit /b 0
:fail
echo.
echo The update could not be installed. Nothing was changed in your game folder;
echo update\rollback.bat puts the project files back as they were if needed.
pause
exit /b 1
:buildfail
echo.
echo The new version did not build (the text above says why). Your saves are safe.
echo To go back: double-click update\rollback.bat (it restores the previous version and builds it).
pause
exit /b 1
