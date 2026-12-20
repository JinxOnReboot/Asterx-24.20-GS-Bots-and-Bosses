param([ValidateSet('Release','Debug')][string]$Configuration = 'Release')
$ErrorActionPreference = 'Stop'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (!(Test-Path -LiteralPath $vswhere)) { throw 'Visual Studio Installer / vswhere was not found.' }
$msbuild = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
if (!$msbuild) { throw 'Install Visual Studio 2022 with Desktop development with C++.' }
$solutionConfiguration = if ($Configuration -eq 'Debug') { 'Z - Debug' } else { 'Release' }
& $msbuild (Join-Path $PSScriptRoot 'Asterx.sln') /t:Build "/p:Configuration=$solutionConfiguration" /p:Platform=x64 /m:1 /nologo
if ($LASTEXITCODE -ne 0) { throw "MSBuild failed with exit code $LASTEXITCODE." }
Write-Host "DLLs: $PSScriptRoot\x64\$Configuration"
