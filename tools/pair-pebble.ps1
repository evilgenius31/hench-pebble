# Prints the two values the Pebble app's settings page asks for: this PC's T3 address and a one-time pairing code.
# Run on the computer where T3 Code is running:  powershell -ExecutionPolicy Bypass -File tools\pair-pebble.ps1
$ErrorActionPreference = 'Stop'
$t3 = Join-Path $env:USERPROFILE '.t3\bin\t3.cmd'
if (-not (Test-Path $t3)) { throw "T3 Code's t3 command was not found at $t3. Open T3 Code once and try again." }
$runtime = Get-Content (Join-Path $env:USERPROFILE '.t3\userdata\server-runtime.json') -Raw | ConvertFrom-Json
$origin = $runtime.origin

# The T3 Connect tunnel address, read with a token that expires in two minutes.
$address = $null
try {
  $tmp = @(& $t3 auth session issue --scope relay:read --ttl 2m --label 'pebble-pair-lookup' --token-only 2>$null) |
    Where-Object { $_ -match '^\S{100,}$' } | Select-Object -Last 1
  $state = Invoke-RestMethod -Uri "$origin/api/connect/link-state" -Headers @{ authorization = "Bearer $tmp" }
  if ($state.linked -and $state.tunnelHostname) { $address = "https://$($state.tunnelHostname)" }
} catch { }

$out = & $t3 pair --scope orchestration:read --scope orchestration:operate --label 'Pebble' --ttl 10m 2>$null
$code = ($out | Where-Object { $_ -match '^Token:\s*(\S+)' } | ForEach-Object { $Matches[1] }) | Select-Object -First 1
if (-not $code) { $out | Write-Host; throw 'Could not mint a pairing code.' }

Write-Host ''
if ($address) {
  Write-Host "Server address:  $address"
} else {
  Write-Host 'Server address:  (T3 Connect is off.) Turn it on with `t3 up --connect`, or use'
  Write-Host '                 http://<this PC''s LAN IP>:3773 after `t3 up` enables local network access.'
}
Write-Host "Pairing code:    $code   (works once, expires in 10 minutes)"
Write-Host ''
Write-Host 'Enter both in the Pebble app: Core app > T3 Client for Pebble > Settings.'
