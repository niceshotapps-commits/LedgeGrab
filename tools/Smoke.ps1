#Requires -Version 7.0
param(
    [switch]$RenderOffscreen,
    [switch]$VerifySettings,
    [string]$GameRoot,
    [string]$EngineRoot = "$PSScriptRoot/../.work/CSS",
    [string]$LoaderArchive = "$PSScriptRoot/../.work/SML-Windows.zip"
)
$ErrorActionPreference = 'Stop'
if (!$GameRoot) {
    $steam = (Get-ItemProperty 'HKCU:/Software/Valve/Steam').SteamPath
    $GameRoot = Join-Path $steam 'steamapps/common/Satisfactory'
}
$GameRoot = (Resolve-Path -LiteralPath $GameRoot).Path
if ((Get-FileHash -LiteralPath $LoaderArchive).Hash -ne '5B7D6C60396F2012BFCB71CF8AF093132958929F73FBA0004D962C753D486359') {
    throw 'Supply the official SML 3.12.1 Windows archive.'
}
& "$PSScriptRoot/Build.ps1" -SmokeTest -EngineRoot $EngineRoot
$work = (Resolve-Path "$PSScriptRoot/../.work").Path
$base = Join-Path $work "Test-$([guid]::NewGuid().ToString('N').Substring(0,8))"
$log = Join-Path $work 'smoke.log'
if ([IO.Path]::GetPathRoot($work) -ne [IO.Path]::GetPathRoot($GameRoot)) {
    throw 'For hard links, keep the workspace and the game on the same volume.'
}
New-Item $base -ItemType Directory | Out-Null
try {
    # Share read-only cooked content and symbols. Use private binaries, mods,
    # settings and saved games. No other mods or player data are copied.
    foreach ($path in 'Engine','FactoryGame/Binaries','FactoryGame/Content','FactoryGame/Plugins') {
        foreach ($file in Get-ChildItem -LiteralPath "$GameRoot/$path" -File -Recurse) {
            $to = Join-Path $base $file.FullName.Substring($GameRoot.Length + 1)
            [IO.Directory]::CreateDirectory((Split-Path $to -Parent)) | Out-Null
            if ($file.Extension -in '.ucas','.utoc','.pak','.pdb') {
                New-Item $to -ItemType HardLink -Target $file.FullName | Out-Null
            } else {
                Copy-Item -LiteralPath $file.FullName -Destination $to
            }
        }
    }
    Copy-Item "$GameRoot/FactoryGameSteam.exe" $base
    $mods = "$base/FactoryGame/Mods"
    Expand-Archive -LiteralPath $LoaderArchive -DestinationPath "$mods/SML"
    Copy-Item "$work/Smoke/Package/LedgeGrab" $mods -Recurse
    Copy-Item "$work/Smoke/Mods/LedgeGrab/Binaries/Win64/*.pdb" "$mods/LedgeGrab/Binaries/Win64/"
    New-Item "$base/TestUser" -ItemType Directory | Out-Null
    $bin = "$base/Engine/Binaries/Win64"
    $flags = 'FactoryGame -unattended -nullrhi -NoSound -nosplash -NoSteam -NoEOS -NoOnlineSubsystem -customconfig= -Offline -NoSentry -nocrashreports -NoLoadingScreen -NoMovies -LedgeGrabTest'
    if ($RenderOffscreen) {
        $flags = $flags.Replace('-nullrhi','-RenderOffscreen -windowed -ResX=1280 -ResY=720 -NoVSync')
    }
    function Invoke-LedgeGrabTestRun([string]$Arguments, [string]$LogPath, [string]$Expected) {
        $Arguments += ' -UserDir="' + $base + '/TestUser" -abslog="' + $LogPath + '"'
        if (Test-Path -LiteralPath $LogPath) { Remove-Item -LiteralPath $LogPath }
        $process = Start-Process "$bin/FactoryGameSteam-Win64-Shipping.exe" -WorkingDirectory $bin -WindowStyle Hidden -PassThru -ArgumentList $Arguments
        if (!$process.WaitForExit(150000)) {
            Stop-Process -InputObject $process
            $process.WaitForExit()
            throw "Timed out. See $LogPath"
        }
        $report = Get-Content -LiteralPath $LogPath | Where-Object { $_ -match 'LogLedgeGrab:' }
        $report
        if ($process.ExitCode -ne 0 -or !($report -match $Expected)) {
            throw "Smoke tests failed. See $LogPath"
        }
    }
    $first = $flags
    if ($VerifySettings) { $first += ' -LedgeGrabSaveOff' }
    Invoke-LedgeGrabTestRun $first $log 'Smoke complete, 0 failures'
    if ($VerifySettings) {
        # Start a second process using just the temporary profile from this run.
        Invoke-LedgeGrabTestRun "$flags -LedgeGrabReload" "$work/smoke-settings.log" 'Reload complete, 0 failures'
    }
} finally {
    $resolved = (Resolve-Path -LiteralPath $base).Path
    if ((Split-Path $resolved -Parent) -eq $work -and (Split-Path $resolved -Leaf) -match '^Test-[a-f0-9]{8}$') {
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
