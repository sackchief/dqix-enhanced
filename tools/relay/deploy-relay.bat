@echo off
rem Puts the relay for playing with friends far away (worker.js) online, on
rem Cloudflare's free plan. Run it once; run it again only if worker.js changes.
rem You need a free Cloudflare account (dash.cloudflare.com/sign-up). An email
rem made just for this is fine: nothing about the account is public.
setlocal
cd /d "%~dp0"
title DQIX Enhanced - putting the relay online
where node >nul 2>&1
if errorlevel 1 (
  echo Installing Node.js ^(one time, needed for Cloudflare's tool^)...
  winget install --id OpenJS.NodeJS.LTS -e --silent --accept-source-agreements --accept-package-agreements
  set "PATH=%ProgramFiles%\nodejs;%PATH%"
)
where node >nul 2>&1
if errorlevel 1 ( echo Node.js could not be installed. Get it from https://nodejs.org and run this again. & goto fail )
rem Cloudflare's tool needs Node.js 22 or newer: an older one is updated first
call :nodemajor
if %NODEMAJOR% GEQ 22 goto nodeok
echo Installing a newer Node.js ^(version %NODEMAJOR% is too old for Cloudflare's tool; one time^)...
winget install --id OpenJS.NodeJS.LTS -e --silent --force --accept-source-agreements --accept-package-agreements
rem the new one first, even if an older Node.js is also on the PATH
set "PATH=%ProgramFiles%\nodejs;%PATH%"
call :nodemajor
if %NODEMAJOR% GEQ 22 goto nodeok
echo.
echo Node.js is still version %NODEMAJOR%. Install the LTS version from https://nodejs.org
echo ^(the big green button^), then run deploy-relay.bat again.
goto fail
:nodeok
echo.
echo == Signing in to Cloudflare: a browser window opens. Sign in and press Allow.
call npx --yes wrangler@4 login
if errorlevel 1 goto fail
echo.
echo == Putting the relay online
echo If it asks for a workers.dev subdomain: pick a name that says nothing about you
echo ^(it becomes part of the relay's public address^), for example dqix-relay-7k2.
call npx --yes wrangler@4 deploy
if errorlevel 1 goto fail
rem Research mode: the key that lets you download the sessions players send (made once, kept in
rem research-key.txt next to this file; never upload that file anywhere)
if exist research-key.txt goto keyok
echo.
echo == Making the key for downloading research sessions (one time)
powershell -NoProfile -Command "$b = New-Object byte[] 24; [Security.Cryptography.RandomNumberGenerator]::Create().GetBytes($b); ($b | ForEach-Object { $_.ToString('x2') }) -join '' | Set-Content -NoNewline -Encoding ascii research-key.txt"
if not exist research-key.txt goto fail
type research-key.txt | npx --yes wrangler@4 secret put RESEARCH_KEY
if errorlevel 1 ( del research-key.txt & goto fail )
:keyok
echo.
echo Done. Copy the https://...workers.dev address shown above and send it to Claude:
echo it goes into the game, so codes work for everyone.
pause
exit /b 0
:nodemajor
set "NODEMAJOR=0"
for /f "tokens=1 delims=v." %%v in ('node --version 2^>nul') do set "NODEMAJOR=%%v"
exit /b 0
:fail
echo.
echo Stopped. Send Claude the text above if it isn't clear why.
pause
exit /b 1
