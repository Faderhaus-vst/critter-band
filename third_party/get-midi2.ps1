# Fetches the Windows MIDI Services API (NuGet package Windows.Devices.Midi2, MIT license, Microsoft) into
# third_party\midi2. Without it Critter Band builds without its own virtual MIDI port (existing outputs only).
# Source: https://github.com/microsoft/MIDI/releases (Preview 11 is the current API as of Nov 2026).
# Holt die Windows-MIDI-Services-Schnittstelle nach third_party\midi2 (ohne GitHub-CLI, direkter Download).

param([string]$Tag = "inbox-preview-11", [string]$Package = "Windows.Devices.Midi2.0.99.92-preview.11.nupkg")

$ErrorActionPreference = "Stop"
$here = $PSScriptRoot
$target = Join-Path $here "midi2"

if (Test-Path (Join-Path $target "ref\native\Windows.Devices.Midi2.winmd")) {
    Write-Host "already there: $target"
    exit 0
}

$nupkg = Join-Path $here $Package
$url = "https://github.com/microsoft/MIDI/releases/download/$Tag/$Package"
Write-Host "downloading $url"
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
Invoke-WebRequest -Uri $url -OutFile $nupkg -UseBasicParsing

New-Item -ItemType Directory -Force $target | Out-Null
$zip = Join-Path $here ($Package -replace '\.nupkg$', '.zip')
Copy-Item $nupkg $zip -Force
Expand-Archive $zip -DestinationPath $target -Force
Remove-Item $zip
Write-Host "extracted to $target"
