# Runs the server checks from docs/SERVER_CHECKS.md against a fresh local server and prints PASS/FAIL for each.
# Exit code 0 if everything passed.
#
#   powershell -ExecutionPolicy Bypass -File tools\run-server-checks.ps1
#
# Needs a Release|x64 build of the server (x64\Release\Server.exe). Refuses to run if anything is already
# listening on port 60000: the checks send malicious messages, and must never reach a real server.
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$gameDir = Join-Path $repo 'x64\Release'
$serverExe = Join-Path $gameDir 'Server.exe'
$client = Join-Path $PSScriptRoot 'testclient\build\test_client.exe'
$logs = Join-Path $PSScriptRoot 'testclient\build\logs'

function Test-PortInUse { [bool](Get-NetTCPConnection -LocalPort 60000 -State Listen -ErrorAction SilentlyContinue) }

if (-not (Test-Path $serverExe)) { Write-Host "No server build at $serverExe (build Server.vcxproj, Release|x64)"; exit 1 }
if (Test-PortInUse) { Write-Host "ABORT: something is already listening on port 60000. Close it first."; exit 1 }

Write-Host "Building the test client..."
cmd /c "`"$PSScriptRoot\testclient\build.bat`"" | Out-Null
if (-not (Test-Path $client)) { Write-Host "Test client build failed (run tools\testclient\build.bat to see why)"; exit 1 }
New-Item -ItemType Directory -Force $logs | Out-Null

Write-Host "Starting a local server..."
# The scenarios walk around a known test map, not the game's hub.
$testMap = Join-Path $PSScriptRoot 'testclient\test-map.tmj'
$server = Start-Process $serverExe -ArgumentList "`"$testMap`"" -WorkingDirectory $gameDir -PassThru -WindowStyle Hidden `
	-RedirectStandardOutput "$logs\server.log" -RedirectStandardError "$logs\server.err"
$deadline = (Get-Date).AddSeconds(30)
while (-not (Get-NetTCPConnection -LocalPort 60000 -State Listen -ErrorAction SilentlyContinue | Where-Object OwningProcess -eq $server.Id)) {
	if ((Get-Date) -gt $deadline -or $server.HasExited) { Write-Host "The server didn't start listening on port 60000"; Stop-Process -Id $server.Id -Force -ErrorAction SilentlyContinue; exit 1 }
	Start-Sleep -Milliseconds 200
}

$results = New-Object System.Collections.Generic.List[string]
function Start-Helper([string[]]$arguments, [string]$name) {
	$p = Start-Process $client -ArgumentList $arguments -PassThru -WindowStyle Hidden -RedirectStandardOutput "$logs\$name.log"
	Start-Sleep -Milliseconds 800 # let it register before the scenario looks for it
	return $p
}
function Invoke-Scenario([string[]]$arguments) {
	Write-Host "  $($arguments -join ' ')"
	foreach ($line in (& $client @arguments)) { if ($line -like 'CHECK *') { $results.Add($line) } }
}

try {
	Write-Host "Running checks..."
	Invoke-Scenario @('malformed')
	Invoke-Scenario @('oversize')
	Invoke-Scenario @('flood')
	Invoke-Scenario @('movement')

	$idle = Start-Helper @('idle', '9') 'idle-for-battlespam'
	Invoke-Scenario @('battlespam')
	$idle.WaitForExit(15000) | Out-Null

	$bot = Start-Helper @('bot', '60', '4') 'slow-bot'
	Invoke-Scenario @('undo')
	Stop-Process -Id $bot.Id -Force -ErrorAction SilentlyContinue

	$leaver = Start-Helper @('idle', '3') 'idle-that-leaves'
	Invoke-Scenario @('leave')
	$leaver.WaitForExit(10000) | Out-Null

	$server.Refresh()
	$alive = -not $server.HasExited
	$results.Add("CHECK server-survived $(if ($alive) { 'PASS' } else { 'FAIL' }) $(if ($alive) { 'still running' } else { 'exited with code 0x{0:X8}' -f $server.ExitCode })")
	if ($alive) {
		$mb = [int]((Get-Process -Id $server.Id).PrivateMemorySize64 / 1MB)
		$results.Add("CHECK server-memory $(if ($mb -lt 500) { 'PASS' } else { 'FAIL' }) $mb MB private (limit 500 MB)")
	}
}
finally {
	Stop-Process -Id $server.Id -Force -ErrorAction SilentlyContinue
}

Write-Host ""
$failed = 0
foreach ($r in $results) {
	$parts = $r -split ' ', 4
	$color = if ($parts[2] -eq 'PASS') { 'Green' } else { $failed++; 'Red' }
	Write-Host ("{0,-4} {1,-32} {2}" -f $parts[2], $parts[1], $parts[3]) -ForegroundColor $color
}
Write-Host ""
Write-Host "$($results.Count - $failed) passed, $failed failed. Logs: $logs"
exit $(if ($failed -eq 0) { 0 } else { 1 })
