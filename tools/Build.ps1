#Requires -Version 7.0
param(
    [string]$EngineRoot = "$PSScriptRoot/../.work/CSS",
    [switch]$SmokeTest
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/..").Path
$builder = (Resolve-Path "$EngineRoot/Engine/Build/BatchFiles/Build.bat").Path
$kind = if ($SmokeTest) { 'Smoke' } else { 'Release' }
$project = "$root/.work/$kind"
$plugin = "$project/Mods/LedgeGrab"
New-Item $project,$plugin -ItemType Directory -Force | Out-Null
Copy-Item "$PSScriptRoot/Host/*" $project -Recurse -Force
# Only compile against the CSS engine. SML metadata is restored for distribution.
$descriptor = Get-Content "$root/LedgeGrab/LedgeGrab.uplugin" -Raw | ConvertFrom-Json
$descriptor.PSObject.Properties.Remove('Plugins')
$descriptor | ConvertTo-Json -Depth 10 | Set-Content "$plugin/LedgeGrab.uplugin"
if (Test-Path -LiteralPath "$plugin/Source") {
    Remove-Item -LiteralPath "$plugin/Source" -Recurse -Force
}
Copy-Item "$root/LedgeGrab/Source" $plugin -Recurse
if ($SmokeTest) {
    Copy-Item "$root/tests/Smoke.inl" "$plugin/Source/LedgeGrab/Private/"
}
& $builder FactoryGameSteam Win64 Shipping "-Project=$project/FactoryGame.uproject" -Module=LedgeGrab -NoHotReload -NoUBTMakefiles -NoUBA -WaitMutex
if ($LASTEXITCODE) { throw "UnrealBuildTool exited with $LASTEXITCODE" }

$stage = "$project/Package/LedgeGrab"
$bin = "$stage/Binaries/Win64"
New-Item $bin -ItemType Directory -Force | Out-Null
Copy-Item "$root/LedgeGrab/LedgeGrab.uplugin" $stage -Force
$library = 'FactoryGameSteam-LedgeGrab-Win64-Shipping.dll'
Copy-Item "$plugin/Binaries/Win64/$library" $bin -Force
# Alpakit sets this same marker for mod modules across game hotfixes.
@{ BuildId='SML'; Modules=@{ LedgeGrab=$library } } | ConvertTo-Json |
    Set-Content "$bin/FactoryGameSteam-Win64-Shipping.modules"
if (!$SmokeTest) {
    New-Item "$root/dist" -ItemType Directory -Force | Out-Null
    $zip = "$root/dist/LedgeGrab-$($descriptor.SemVersion)-Steam-Win64.zip"
    Compress-Archive -Path "$stage/*" -DestinationPath $zip -Force
    Get-FileHash $zip | Format-List
} else {
    Write-Output "Smoke test plugin staged in $stage"
}
