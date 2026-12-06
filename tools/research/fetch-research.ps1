# Downloads the research sessions players sent (Help > Research mode) into research-sessions\ in the
# project folder: one zip each, <number>-<version>.zip. Only new ones. (fetch-research.bat runs this, and the
# daily scheduled task that schedule-fetch-research.bat sets up; each run adds a line to fetch-log.txt there.)
$ErrorActionPreference = 'Stop'
Set-Location (Join-Path $PSScriptRoot '..\..')
$keyFile = 'tools\relay\research-key.txt'
if (-not (Test-Path $keyFile)) { throw "There's no $keyFile yet: run tools\relay\deploy-relay.bat first." }
$key = (Get-Content -Raw $keyFile).Trim()
$m = [regex]::Match((Get-Content -Raw 'runtime\relay_url.h'), 'DQIX_RELAY_URL "([^"]+)"')
if (-not $m.Success) { throw 'No relay address in runtime\relay_url.h' }
$relay = $m.Groups[1].Value.TrimEnd('/')
New-Item -ItemType Directory -Force 'research-sessions' | Out-Null
$list = @((Invoke-WebRequest -UseBasicParsing "$relay/research/list?key=$key").Content -split "`n" | Where-Object { $_.Trim() })
$new = 0
foreach ($line in $list) {
    $f = $line.Trim() -split "`t"
    $out = "research-sessions\$($f[0])-$($f[2]).zip"
    if (Test-Path $out) { continue }
    Invoke-WebRequest -UseBasicParsing "$relay/research/get?id=$($f[0])&key=$key" -OutFile $out
    $new++
}
$msg = "$($list.Count) sessions on the relay, $new new: in research-sessions"
Write-Host $msg
Add-Content 'research-sessions\fetch-log.txt' "$(Get-Date -Format 'yyyy-MM-dd HH:mm')  $msg"
