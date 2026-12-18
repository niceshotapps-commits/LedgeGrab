#Requires -Version 7.0
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/..").Path
$vs = & "${env:ProgramFiles(x86)}/Microsoft Visual Studio/Installer/vswhere.exe" -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'MSVC x64 tools not found' }
$env:Path = "${env:ProgramFiles(x86)}/Microsoft Visual Studio/Installer;$env:Path"
Import-Module "$vs/Common7/Tools/Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64'
New-Item "$root/.work" -ItemType Directory -Force | Out-Null
& cl.exe /nologo /std:c++20 /utf-8 /EHsc /W4 /WX "/I$root/LedgeGrab/Source/LedgeGrab/Private" "$root/tests/MantleTests.cpp" "/Fo$root/.work/MantleTests.obj" "/Fe$root/.work/MantleTests.exe"
if ($LASTEXITCODE) { throw 'Test build failed' }
& "$root/.work/MantleTests.exe"
if ($LASTEXITCODE) { throw 'Tests failed' }
