@echo off
rem Downloads the research sessions players sent (Help > Research mode) into research-sessions\
rem in the project folder. Needs tools\relay\research-key.txt (deploy-relay.bat makes it).
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0fetch-research.ps1"
if errorlevel 1 ( echo. & echo Stopped: send Claude the text above. )
pause
