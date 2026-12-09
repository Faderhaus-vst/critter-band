<#
    Critter Band veroeffentlichen (lokal gebaut):

        .\release.ps1 0.2.0 "Was ist neu"      Version setzen, bauen, testen, Zip packen, committen, taggen, pushen,
                                               Release mit CritterBand-Standalone.zip anlegen
        .\release.ps1 -PackageOnly             nur bauen, testen und CritterBand-Standalone.zip packen (kein Git, kein Release)

    Release-Datei (Faderhaus-Katalog: "standalone": { "asset": "CritterBand-Standalone.zip", "folder": "Critter Band",
    "exe": "Critter Band.exe" }): im Zip liegen direkt, ohne Unterordner,
        Critter Band.exe
        Windows.Devices.Midi2.dll   (Windows MIDI Services, fuer den eigenen MIDI-Port "Critter Band")
        Windows.Devices.Midi2.pri
    Die Faderhaus-App legt alles, was neben der exe liegt, mit in %LOCALAPPDATA%\Programs\Critter Band.
#>
param(
    [string]$Version = "",
    [string]$Notes = "",
    [switch]$PackageOnly
)

$ErrorActionPreference = "Continue"
Set-Location $PSScriptRoot

$asset = "CritterBand-Standalone.zip"
$appFiles = @("Critter Band.exe", "Windows.Devices.Midi2.dll", "Windows.Devices.Midi2.pri")

function Invoke-Git
{
    $output = & git @args 2>&1
    $output | ForEach-Object { Write-Host "  $_" }
    if ($LASTEXITCODE -ne 0) { throw "git $($args -join ' ') ist fehlgeschlagen (Exit-Code $LASTEXITCODE)." }
}

function Invoke-Checked ([string]$what, [scriptblock]$block)
{
    Write-Host "== $what"
    & $block | ForEach-Object { Write-Host "   $_" }
    if ($LASTEXITCODE -ne 0) { throw "$what ist fehlgeschlagen (Exit-Code $LASTEXITCODE)." }
}

function New-ReleaseZip
{
    # Windows MIDI Services-Schnittstelle muss da sein, sonst fehlt der eigene Port
    Invoke-Checked "Windows.Devices.Midi2 holen" { & "$PSScriptRoot\third_party\get-midi2.ps1" }

    Invoke-Checked "CMake konfigurieren" { cmake -S . -B build -A x64 }
    Invoke-Checked "Bauen (max. 2 Jobs)" {
        cmake --build build --config Release --target Hummingbird_Standalone PitchTest HummingbirdHostTest HummingbirdI18nTest DesignSystemTest -- /m:2
    }

    Invoke-Checked "PitchTest" { & "build\PitchTest_artefacts\Release\PitchTest.exe" }
    Invoke-Checked "HostTest" { & "build\Release\HummingbirdHostTest.exe" }
    Invoke-Checked "I18nTest" { "" | & "build\HummingbirdI18nTest_artefacts\Release\HummingbirdI18nTest.exe" }
    Invoke-Checked "DesignSystemTest" { & "build\DesignSystemTest_artefacts\Release\DesignSystemTest.exe" }

    $app = Join-Path $PSScriptRoot "build\Hummingbird_artefacts\Release\Standalone"
    $paths = foreach ($f in $appFiles)
    {
        $p = Join-Path $app $f
        if (-not (Test-Path $p)) { throw "Im Build fehlt $f ($p)." }
        $p
    }

    $zip = Join-Path $PSScriptRoot "build\$asset"
    Remove-Item $zip -ErrorAction SilentlyContinue
    Compress-Archive -Path $paths -DestinationPath $zip
    Write-Host "== gepackt: $zip"
    return $zip
}

try
{
    if ($PackageOnly)
    {
        $zip = New-ReleaseZip
        Write-Host ""
        Write-Host "Fertig (nichts committet, kein Release): $zip"
        exit 0
    }

    if ($Version -notmatch '^\d+\.\d+\.\d+$') { throw "Version bitte als X.Y.Z angeben, z.B. 0.2.0 (oder -PackageOnly)" }

    $current = (Get-Content VERSION -TotalCount 1).Trim()
    if ([version]$Version -le [version]$current) { throw "Neue Version ($Version) muss hoeher sein als die aktuelle ($current)." }
    if (git tag -l "v$Version") { throw "Tag v$Version gibt es schon." }
    if ([string]::IsNullOrWhiteSpace($Notes)) { $Notes = "Critter Band $Version" }

    [IO.File]::WriteAllText((Join-Path $PSScriptRoot "VERSION"), "$Version`n")
    $zip = New-ReleaseZip

    Invoke-Git add -A
    Invoke-Git commit -m "Version $Version"
    Invoke-Git tag -a "v$Version" -m $Notes
    Invoke-Git push origin HEAD
    Invoke-Git push origin "v$Version"
    Invoke-Checked "Release anlegen" { gh release create "v$Version" $zip --verify-tag --title "Critter Band v$Version" --notes $Notes }
}
catch
{
    Write-Host ""
    Write-Host "FEHLER: $_" -ForegroundColor Red
    Write-Host "Pruefe mit 'git status' und 'git log', was schon passiert ist."
    exit 1
}

Write-Host ""
Write-Host "v$Version ist veroeffentlicht (lokal gebaut). Die Faderhaus-App installiert es als Programm unter Instrumente."
