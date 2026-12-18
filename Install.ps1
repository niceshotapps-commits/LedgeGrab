#Requires -Version 5.1
[CmdletBinding(SupportsShouldProcess)]
param([string]$GameRoot, [switch]$Update)
$ErrorActionPreference = 'Stop'
if (!$GameRoot) {
    $steam = (Get-ItemProperty 'HKCU:/Software/Valve/Steam').SteamPath
    $GameRoot = Join-Path $steam 'steamapps/common/Satisfactory'
}
$GameRoot = (Resolve-Path -LiteralPath $GameRoot).Path
$version = Get-Content -LiteralPath "$GameRoot/Engine/Binaries/Win64/FactoryGameSteam-Win64-Shipping.version" -Raw | ConvertFrom-Json
if ($version.Changelist -notin 523335,588266) {
    throw "This installer targets Steam builds 523335 and 588266. Found $($version.Changelist). Check compatibility before installing manually."
}
if (Get-Process -Name 'FactoryGameSteam*' -ErrorAction SilentlyContinue) {
    throw 'Close Satisfactory before installing.'
}
$mods = Join-Path $GameRoot 'FactoryGame/Mods'
$release = (Get-Content "$PSScriptRoot/LedgeGrab/LedgeGrab.uplugin" -Raw | ConvertFrom-Json).SemVersion
$package = (Resolve-Path "$PSScriptRoot/dist/LedgeGrab-$release-Steam-Win64.zip").Path
$existing = Test-Path -LiteralPath "$mods/LedgeGrab"
if ($existing) {
    if (!$Update) { throw "Already installed. Use -Update to back up and replace Ledge Grab." }
    $previous = Get-Content -LiteralPath "$mods/LedgeGrab/LedgeGrab.uplugin" -Raw | ConvertFrom-Json
    if ($previous.FriendlyName -ne 'Ledge Grab' -or [version]$previous.SemVersion -gt [version]$release) {
        throw 'Unexpected plugin or newer version already present. No files replaced.'
    }
}
$needsLoader = !(Test-Path -LiteralPath "$mods/SML")
if (!$needsLoader) {
    $sml = Get-Content -LiteralPath "$mods/SML/SML.uplugin" -Raw | ConvertFrom-Json
    if ([version]$sml.SemVersion -lt [version]'3.12.1' -or [version]$sml.SemVersion -ge [version]'4.0.0') {
        throw 'Use Satisfactory Mod Manager to select a compatible SML 3.x release (3.12.1 or later).'
    }
}
if (!$PSCmdlet.ShouldProcess($mods, "Install Ledge Grab $release (add SML 3.12.1 = $needsLoader)")) { return }
if ($needsLoader) {
    $loader = "$PSScriptRoot/.work/SML-Windows.zip"
    if (!(Test-Path -LiteralPath $loader)) {
        New-Item "$PSScriptRoot/.work" -ItemType Directory -Force | Out-Null
        Invoke-WebRequest -UseBasicParsing -Uri 'https://github.com/satisfactorymodding/SatisfactoryModLoader/releases/download/v3.12.1/SML-Windows.zip' -OutFile $loader
    }
    if ((Get-FileHash -LiteralPath $loader).Hash -ne '5B7D6C60396F2012BFCB71CF8AF093132958929F73FBA0004D962C753D486359') {
        throw "SML checksum mismatch. Check $loader."
    }
    Expand-Archive -LiteralPath $loader -DestinationPath "$mods/SML"
}
if ($existing) {
    $backup = "$PSScriptRoot/dist/Backup-LedgeGrab-$(Get-Date -Format yyyyMMdd-HHmmss).zip"
    Compress-Archive -Path "$mods/LedgeGrab/*" -DestinationPath $backup
    Write-Output "Previous version saved in $backup"
}
try {
    Expand-Archive -LiteralPath $package -DestinationPath "$mods/LedgeGrab" -Force
} catch {
    if ($existing) { Expand-Archive -LiteralPath $backup -DestinationPath "$mods/LedgeGrab" -Force }
    throw
}
Write-Output "Installed Ledge Grab in $mods/LedgeGrab. Launch Satisfactory through Steam."
