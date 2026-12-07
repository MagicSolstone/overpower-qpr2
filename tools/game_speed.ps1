# Reports the running race's speed against real time. Start a race first.
#   powershell -ExecutionPolicy Bypass -File tools\game_speed.ps1
#   ... -Rate 120      also changes the race step rate in the running game
param(
    [int]$Seconds = 20,
    [int]$Rate = 0,
    [int]$After = 5
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$build = Join-Path $root 'build-tools'
$exe = Join-Path $build 'game_speed.exe'
$source = Join-Path $PSScriptRoot 'game_speed.c'

if (-not (Test-Path $exe) -or (Get-Item $exe).LastWriteTime -lt (Get-Item $source).LastWriteTime) {
    New-Item -ItemType Directory -Force $build | Out-Null
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vs = & $vswhere -latest -products * -property installationPath
    $vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    cmd /c "`"$vcvars`" >nul 2>nul && cl /nologo /O2 /W3 /Fo`"$build\\`" /Fe`"$exe`" `"$source`" dbghelp.lib"
    if ($LASTEXITCODE) { throw 'Build failed' }
}
& $exe $Seconds $Rate $After
