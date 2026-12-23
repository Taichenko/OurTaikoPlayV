# Deploy a built VPK to a Vita running VitaShell / vitacompanion over FTP.
#
#   pwsh -File port/scripts/deploy-vita.ps1 -VitaIp 192.168.1.50 -Vpk build/vita/ourtaiko.vpk
#
# Packet 1337 is the FTP port vitacompanion/VitaShell opens; the VPK lands in ux0: and is then
# installed from VitaShell's file browser (a plain FTP upload does not run the installer).
# This is the *Windows-side* half of the hybrid workflow: build in WSL2, deploy from Windows,
# because WSL2's NAT makes an inbound LAN FTP session needlessly fiddly.

param(
  [Parameter(Mandatory = $true)][string]$VitaIp,
  [Parameter(Mandatory = $true)][string]$Vpk,
  [int]$Port = 1337,
  [string]$RemoteDir = "ux0:/"
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path -LiteralPath $Vpk)) {
  throw "VPK not found: $Vpk"
}

$name = Split-Path -Leaf $Vpk
$uri = "ftp://${VitaIp}:${Port}/${RemoteDir}${name}"
# VitaShell/vitacompanion accept anonymous FTP; keep the URL free of credentials.
Write-Host "uploading $(Resolve-Path $Vpk) -> $uri"

& curl.exe --fail --silent --show-error --ftp-create-dirs -T "$(Resolve-Path $Vpk)" $uri
if ($LASTEXITCODE -ne 0) {
  throw "curl failed with exit code $LASTEXITCODE (check the IP, that VitaShell's FTP server is running, and the firewall)"
}

Write-Host "uploaded. Open VitaShell -> ux0:/$name and install."
