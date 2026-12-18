#Requires -Version 7.0
param(
    [switch]$RenderOffscreen,
    [switch]$VerifySettings,
    [switch]$Coop,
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
    if ($Coop) {
        # Start two isolated game processes with a private UDP port and no online services.
        $socket = [Net.Sockets.UdpClient]::new([Net.IPEndPoint]::new([ipaddress]::Loopback, 0))
        $port = $socket.Client.LocalEndPoint.Port
        $socket.Dispose()
        $flags = $flags.Replace('-LedgeGrabTest', "-MULTIHOME=127.0.0.1 -LedgeGrabPort=$port")
        $processes = @()
        try {
            foreach ($side in 'Host','Guest') {
                $profilePath = New-Item "$base/$side" -ItemType Directory
                $logPath = "$work/coop-$side.log"
                if (Test-Path -LiteralPath $logPath) { Remove-Item -LiteralPath $logPath }
                $argsLine = "$flags -LedgeGrab$side -UserDir=`"$profilePath`" -abslog=`"$logPath`""
                if ($side -eq 'Host') { $argsLine += " -Port=$port" }
                $processes += Start-Process "$bin/FactoryGameSteam-Win64-Shipping.exe" -WorkingDirectory $bin -WindowStyle Hidden -PassThru -ArgumentList $argsLine
                if ($side -eq 'Host') {
                    $deadline = [datetime]::UtcNow.AddSeconds(90)
                    while (!(Test-Path -LiteralPath $logPath) -or !(Select-String -Path $logPath -Pattern 'Loopback listen 1' -Quiet -ErrorAction SilentlyContinue)) {
                        if ($processes[0].HasExited -or [datetime]::UtcNow -gt $deadline) { throw "Host did not start. See $logPath" }
                        Start-Sleep -Milliseconds 500
                    }
                }
            }
            $deadline = [datetime]::UtcNow.AddSeconds(90)
            do {
                Start-Sleep -Milliseconds 500
                $ok = (Select-String -Path "$work/coop-Host.log" -Pattern 'Coop PASS' -Quiet) -and
                      (Select-String -Path "$work/coop-Guest.log" -Pattern 'Coop PASS' -Quiet)
                if ($ok) {
                    $locations = foreach ($side in 'Host','Guest') {
                        $report = Get-Content -LiteralPath "$work/coop-$side.log"
                        if (!($report -match 'Guest options synchronized')) { throw "$side did not receive settings." }
                        ($report -match 'Coop PASS at ' | Select-Object -First 1) -replace '^.*Coop PASS at ', ''
                    }
                    if (!$locations[0] -or $locations[0] -ne $locations[1]) { throw "Host and guest disagree on landing." }
                    Write-Output "Loopback host and guest landed at $($locations[0])."
                    return
                }
            } while ([datetime]::UtcNow -lt $deadline -and !($processes | Where-Object HasExited))
            throw "Check $work/coop-Host.log and coop-Guest.log"
        } finally {
            foreach ($process in $processes) {
                if (!$process.HasExited) { Stop-Process -InputObject $process }
                $process.WaitForExit()
            }
        }
    }
    $first = $flags
    if ($VerifySettings) { $first += ' -LedgeGrabSaveOff' }
    Invoke-LedgeGrabTestRun $first $log 'Smoke complete, 0 failures'
    if ($VerifySettings) {
        # Start a second process using just the temporary profile from this run.
        Invoke-LedgeGrabTestRun "$flags -LedgeGrabReload -language=pl" "$work/smoke-settings.log" 'Reload complete, 0 failures'
    }
} finally {
    $resolved = (Resolve-Path -LiteralPath $base).Path
    if ((Split-Path $resolved -Parent) -eq $work -and (Split-Path $resolved -Leaf) -match '^Test-[a-f0-9]{8}$') {
        for ($attempt = 0; $attempt -lt 20; $attempt++) {
            try {
                Remove-Item -LiteralPath $resolved -Recurse -Force
                break
            } catch {
                if ($attempt -eq 19 -or !(Test-Path -LiteralPath $resolved)) { throw }
                Start-Sleep -Seconds 1
            }
        }
    }
}
