param(
    [Parameter(Mandatory)][string]$Exe,       # ...\FortniteGame\Binaries\Win64\FortniteClient-Win64-Shipping.exe
    [string]$Engine = '5.1'                   # engine version of the build
)
# Builds tests/offline_scan.cpp against the Release x64 objects and runs it. Build the solution first (Build.ps1).
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -version '[17.0,18.0)' -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if (!$vs) { throw 'Visual Studio 2022 with the C++ tools was not found.' }
$out = Join-Path $root 'x64\tests'
New-Item -ItemType Directory -Force $out | Out-Null
$objects = Get-ChildItem (Join-Path $root 'Asterx') -Recurse -Filter *.obj | Where-Object { $_.Directory.Name -eq 'Release' -and $_.Name -ne 'dllmain.obj' } | ForEach-Object { '"' + $_.FullName + '"' }
if (!$objects) { throw 'No Release objects found, run Build.ps1 first.' }
[IO.File]::WriteAllLines("$out\link.rsp", [string[]]$objects)
$cmd = @"
@echo off
call "$vs\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d "$root\Asterx"
cl /nologo /c /std:c++latest /permissive- /O2 /MD /EHsc /DNDEBUG /DUNICODE /D_UNICODE /I. /I"$root\tests" "$root\tests\offline_scan.cpp" /Fo"$out\\"
if errorlevel 1 exit /b 1
link /nologo /LTCG /SUBSYSTEM:CONSOLE /IGNORE:4098 /OUT:"$out\offline_scan.exe" "$out\offline_scan.obj" ole32.lib user32.lib @..\x64\tests\link.rsp
"@
[IO.File]::WriteAllText("$out\build.cmd", $cmd, [Text.Encoding]::Default)
& cmd /c "$out\build.cmd"
if ($LASTEXITCODE -ne 0) { throw "offline_scan did not build ($LASTEXITCODE)." }
& "$out\offline_scan.exe" $Exe $Engine
exit $LASTEXITCODE
