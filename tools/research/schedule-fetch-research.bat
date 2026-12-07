@echo off
rem Downloads the research sessions by itself, every day: sets up a Windows scheduled task
rem ("DQIX research sessions") that runs fetch-research.ps1 at 4 am, or as soon as the PC is on
rem after a missed day. It runs hidden, as you, only while you're signed in; each run adds a line
rem to research-sessions\fetch-log.txt. Run this again with "remove" (schedule-fetch-research.bat
rem remove) to stop it. Moved the project folder? Run this again.
setlocal
set "TASK=DQIX research sessions"
if /i "%~1"=="remove" (
  powershell -NoProfile -Command "Unregister-ScheduledTask -TaskName '%TASK%' -Confirm:$false" && echo The daily download is off.
  pause & exit /b
)
set "PS1=%~dp0fetch-research.ps1"
powershell -NoProfile -ExecutionPolicy Bypass -Command ^
  "$a = New-ScheduledTaskAction -Execute 'powershell.exe' -Argument ('-NoProfile -WindowStyle Hidden -ExecutionPolicy Bypass -File \"' + $env:PS1 + '\"');" ^
  "$t = New-ScheduledTaskTrigger -Daily -At 4am;" ^
  "$s = New-ScheduledTaskSettingsSet -StartWhenAvailable -RunOnlyIfNetworkAvailable -ExecutionTimeLimit (New-TimeSpan -Hours 1);" ^
  "Register-ScheduledTask -TaskName $env:TASK -Action $a -Trigger $t -Settings $s -Force | Out-Null;" ^
  "Start-ScheduledTask -TaskName $env:TASK"
if errorlevel 1 ( echo. & echo Stopped: send Claude the text above. & pause & exit /b 1 )
echo The research sessions now download by themselves every day (4 am, or when the PC is next on).
echo It just ran once: see research-sessions\fetch-log.txt in a moment.
echo To stop it: schedule-fetch-research.bat remove
pause
