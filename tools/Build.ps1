#Requires -Version 7.0
param(
    [string]$EngineRoot = "$PSScriptRoot/../.work/CSS",
    [switch]$SmokeTest,
    [switch]$Ficsit
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/..").Path
$builder = (Resolve-Path "$EngineRoot/Engine/Build/BatchFiles/Build.bat").Path
if ($Ficsit -and $SmokeTest) { throw 'The test harness cannot be published.' }
$kind = if ($SmokeTest) { 'Smoke' } elseif ($Ficsit) { 'Ficsit' } else { 'Release' }
$project = "$root/.work/$kind"
$plugin = "$project/Mods/LedgeGrab"
New-Item $project,$plugin -ItemType Directory -Force | Out-Null
Copy-Item "$PSScriptRoot/Host/*" $project -Recurse -Force
# Only compile against the CSS engine. SML metadata is restored for distribution.
$descriptor = Get-Content "$root/LedgeGrab/LedgeGrab.uplugin" -Raw | ConvertFrom-Json
if ($Ficsit -and ($descriptor.VersionName -cne $descriptor.SemVersion -or
    $descriptor.Version -ne ([version]$descriptor.SemVersion).Major)) {
    throw 'FICSIT requires Version to match the major part of SemVersion and VersionName to match SemVersion.'
}
$descriptor.PSObject.Properties.Remove('Plugins')
$descriptor | ConvertTo-Json -Depth 10 | Set-Content "$plugin/LedgeGrab.uplugin"
if (Test-Path -LiteralPath "$plugin/Source") {
    $oldSource = (Resolve-Path -LiteralPath "$plugin/Source").Path
    if ($oldSource -ne [IO.Path]::GetFullPath("$plugin/Source") -or (Get-Item -LiteralPath $oldSource).LinkType) {
        throw 'Unexpected staging path'
    }
    Remove-Item -LiteralPath $oldSource -Recurse -Force
}
Copy-Item "$root/LedgeGrab/Source" $plugin -Recurse
if ($SmokeTest) {
    Copy-Item "$root/tests/Smoke.inl","$root/tests/Coop.inl" "$plugin/Source/LedgeGrab/Private/"
}
$stage = "$project/Package/LedgeGrab"
$bin = "$stage/Binaries/Win64"
New-Item $bin -ItemType Directory -Force | Out-Null
Copy-Item "$root/LedgeGrab/LedgeGrab.uplugin" $stage -Force
$files = @('LedgeGrab.uplugin')
$targets = if ($Ficsit) { 'FactoryGameSteam', 'FactoryGameEGS' } else { 'FactoryGameSteam' }
foreach ($target in $targets) {
    & $builder $target Win64 Shipping "-Project=$project/FactoryGame.uproject" -Module=LedgeGrab -NoHotReload -NoUBTMakefiles -NoUBA -WaitMutex
    if ($LASTEXITCODE) { throw "UnrealBuildTool exited with $LASTEXITCODE for $target" }

    $library = "$target-LedgeGrab-Win64-Shipping.dll"
    $manifest = "$target-Win64-Shipping.modules"
    Copy-Item "$plugin/Binaries/Win64/$library" $bin -Force
    # Match Alpakit's module ID for compatibility across game hotfixes.
    @{ BuildId='SML'; Modules=@{ LedgeGrab=$library } } | ConvertTo-Json |
        Set-Content "$bin/$manifest" -Encoding utf8NoBOM
    $files += "Binaries/Win64/$library", "Binaries/Win64/$manifest"
}
if ($SmokeTest) {
    Write-Output "Smoke test plugin staged in $stage"
    return
}

# Alpakit Release nests each platform under its cook target, with both launchers
# in Windows. Only archive the files built above, never the entire staging tree.
$prefix = if ($Ficsit) { 'Windows/' } else { '' }
$filename = if ($Ficsit) { 'LedgeGrab.zip' } else { "LedgeGrab-$($descriptor.SemVersion)-Steam-Win64.zip" }
New-Item "$root/dist" -ItemType Directory -Force | Out-Null
$zip = "$root/dist/$filename"
$temp = "$project/$([guid]::NewGuid().ToString('N')).zip"
$archive = [IO.Compression.ZipFile]::Open($temp, [IO.Compression.ZipArchiveMode]::Create)
try {
    foreach ($file in $files) {
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, "$stage/$file", "$prefix$file")
    }
} finally { $archive.Dispose() }
if ($Ficsit) {
    & "$PSScriptRoot/TestUpload.ps1" -Archive $temp
}
[IO.File]::Move($temp, $zip, $true)
Get-FileHash $zip | Format-List
