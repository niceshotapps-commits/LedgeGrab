#Requires -Version 7.0
param([string]$Archive = "$PSScriptRoot/../dist/LedgeGrab.zip")
$ErrorActionPreference = 'Stop'
$zip = [IO.Compression.ZipFile]::OpenRead((Resolve-Path -LiteralPath $Archive).Path)
try {
    function Read-UploadEntry([string]$Path) {
        $entry = $zip.GetEntry("Windows/$Path")
        if (!$entry -or !$entry.Length -or $entry.Length -gt 16MB) { throw "Invalid or missing $Path" }
        $buffer = [IO.MemoryStream]::new()
        $stream = $entry.Open()
        try {
            $stream.CopyTo($buffer)
            return ,$buffer.ToArray()
        } finally {
            $stream.Dispose()
            $buffer.Dispose()
        }
    }

    # The entire code-only release is one descriptor and two DLL/manifest pairs.
    if ($zip.Entries.Count -ne 5) { throw 'Unexpected file count in the Windows release.' }
    $descriptor = [Text.Encoding]::UTF8.GetString((Read-UploadEntry 'LedgeGrab.uplugin')) | ConvertFrom-Json
    if ($descriptor.FileVersion -ne 3 -or $descriptor.Modules.Count -ne 1 -or
        $descriptor.Modules[0].Name -cne 'LedgeGrab' -or $descriptor.CanContainContent -or
        $descriptor.VersionName -cne $descriptor.SemVersion -or
        $descriptor.Version -ne ([version]$descriptor.SemVersion).Major -or
        !$descriptor.GameVersion -or $descriptor.RequiredOnRemote -ne $false -or
        !($descriptor.Plugins | Where-Object { $_.Name -ceq 'SML' -and $_.Enabled -and $_.SemVersion })) {
        throw 'Invalid version, module, target or dependency information.'
    }

    foreach ($target in 'FactoryGameSteam','FactoryGameEGS') {
        $module = "Binaries/Win64/$target-Win64-Shipping.modules"
        $dll = "$target-LedgeGrab-Win64-Shipping.dll"
        $manifest = [Text.Encoding]::UTF8.GetString((Read-UploadEntry $module)) | ConvertFrom-Json
        if ($manifest.BuildId -cne 'SML' -or $manifest.Modules.LedgeGrab -cne $dll) {
            throw "Module manifest mismatch for $target"
        }
        $bytes = Read-UploadEntry "Binaries/Win64/$dll"
        $pe = [BitConverter]::ToInt32($bytes, 60)
        if ([BitConverter]::ToUInt16($bytes,0) -ne 0x5a4d -or [BitConverter]::ToUInt32($bytes,$pe) -ne 0x4550 -or
            [BitConverter]::ToUInt16($bytes,$pe+4) -ne 0x8664 -or !([BitConverter]::ToUInt16($bytes,$pe+22) -band 0x2000)) {
            throw "$target is not a Win64 DLL"
        }
        $ascii = [Text.Encoding]::ASCII.GetString($bytes)
        if (!$ascii.Contains("$target-Engine-Win64-Shipping.dll")) { throw "Wrong engine libraries for $target" }
        foreach ($text in $ascii,[Text.Encoding]::Unicode.GetString($bytes),[Text.Encoding]::Unicode.GetString($bytes,1,$bytes.Length-1)) {
            if ($text -match 'LedgeGrabTest|Smoke complete|LedgeGrabSaveOff|[A-Z]:[\\/](Users|Documents and Settings)[\\/]') {
                throw "Test harness or personal path in $dll"
            }
        }
    }
    "Verified Windows release $($descriptor.SemVersion) for Steam and Epic."
} finally { $zip.Dispose() }
