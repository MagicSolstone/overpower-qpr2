# Samples the running game's busiest thread (graphics emulation). Start a race first, then run this.
#   powershell -ExecutionPolicy Bypass -File tools\profile_game.ps1 [-Seconds 30]
param(
    [int]$Seconds = 30,
    [int]$Threads = 1,
    [string]$Output
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$build = Join-Path $root 'build-tools'
$exe = Join-Path $build 'sample_threads.exe'
$source = Join-Path $PSScriptRoot 'sample_threads.c'

if (-not (Test-Path $exe) -or (Get-Item $exe).LastWriteTime -lt (Get-Item $source).LastWriteTime) {
    New-Item -ItemType Directory -Force $build | Out-Null
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vs = & $vswhere -latest -products * -property installationPath
    $vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    cmd /c "`"$vcvars`" >nul && cl /nologo /O2 /W3 /Fo`"$build\\`" /Fe`"$exe`" `"$source`" dbghelp.lib winmm.lib"
    if ($LASTEXITCODE) { throw 'Sampler build failed' }
}

if (-not (Get-Process qpr2_recomp -ErrorAction SilentlyContinue)) {
    throw 'The game is not running.'
}
if (-not $Output) {
    $Output = Join-Path $root "logs\profile-$(Get-Date -Format yyyyMMdd-HHmmss).txt"
}
New-Item -ItemType Directory -Force (Split-Path $Output -Parent) | Out-Null
Write-Host "Sampling for $Seconds seconds..."
& $exe qpr2_recomp $Seconds $Threads | Out-File -Encoding utf8 $Output
Write-Host "Wrote $Output"
