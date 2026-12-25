@echo off
rem Puts back the version from before the last update and builds it.
setlocal
rem some programs start others with NoDefaultCurrentDirectoryInExePath set: commands are then not
rem looked for in this folder, so everything here is called with its path
set NoDefaultCurrentDirectoryInExePath=
cd /d "%~dp0.."
if not exist update\previous\BUILD.bat ( echo There is no previous version here. & pause & exit /b 1 )
robocopy update\previous . /E /NFL /NDL /NJH /NJS /NP >nul
if errorlevel 8 ( echo Copying back failed. & pause & exit /b 1 )
rem the code folders exactly as they were (files the newer version added would stop the build)
for %%d in (runtime tools tests recomp third_party) do if exist "update\previous\%%d" (
    robocopy "update\previous\%%d" "%%d" /MIR /XF research-key.txt /NFL /NDL /NJH /NJS /NP >nul
    if errorlevel 8 ( echo Copying back failed. & pause & exit /b 1 )
)
set DQIX_NOPAUSE=1
call .\BUILD.bat
if errorlevel 1 ( pause & exit /b 1 )
start "" "game\dqix.exe"
