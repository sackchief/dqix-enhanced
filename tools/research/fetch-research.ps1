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
# a session the game sent twice (before the relay knew a repeat, v36.5) is the same bytes: one copy is kept,
# the other goes to research-sessions\duplicates (so it isn't downloaded again, nor replayed twice)
New-Item -ItemType Directory -Force 'research-sessions\duplicates' | Out-Null
$seen = @{}
foreach ($z in Get-ChildItem 'research-sessions\*.zip' | Sort-Object { [int]($_.Name -split '-')[0] }) {
    $h = (Get-FileHash -Algorithm SHA256 $z.FullName).Hash
    if ($seen.ContainsKey($h)) { Move-Item -Force $z.FullName 'research-sessions\duplicates\' } else { $seen[$h] = $z.Name }
}
$new = 0; $dup = 0
foreach ($line in $list) {
    $f = $line.Trim() -split "`t"
    $name = "$($f[0])-$($f[2]).zip"
    $out = "research-sessions\$name"
    if ((Test-Path $out) -or (Test-Path "research-sessions\duplicates\$name")) { continue }
    Invoke-WebRequest -UseBasicParsing "$relay/research/get?id=$($f[0])&key=$key" -OutFile $out
    $h = (Get-FileHash -Algorithm SHA256 $out).Hash
    if ($seen.ContainsKey($h)) { Move-Item -Force $out 'research-sessions\duplicates\'; $dup++; continue }
    $seen[$h] = $name
    $new++
}
$msg = "$($list.Count) sessions on the relay, $new new" + $(if ($dup) { ", $dup sent twice (in duplicates)" } else { "" }) + ": in research-sessions"
Write-Host $msg
Add-Content 'research-sessions\fetch-log.txt' "$(Get-Date -Format 'yyyy-MM-dd HH:mm')  $msg"
