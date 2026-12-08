# Builds tools\replay.c and replays a recorded frame (docs\native-renderer.md).
param([string]$Recording, [string]$Picture, [int]$Scale = 3)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
if (-not $Recording) { $Recording = Join-Path $root 'logs\capture\frozen.qpr2' }
if (-not $Picture) { $Picture = Join-Path $root 'logs\capture\replay.bmp' }
if (-not (Test-Path $Recording)) { throw "No recording at $Recording. See docs\native-renderer.md." }
$build = Join-Path $root 'build-tools'
New-Item -ItemType Directory -Force $build | Out-Null

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -property installationPath
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
$cl = "cl /nologo /O2 /W3 /D_CRT_SECURE_NO_WARNINGS /I `"$root\src\render`" /Fo`"$build\\`" " +
      "/Fe`"$build\replay.exe`" `"$PSScriptRoot\replay.c`" `"$root\src\render\vsh_hlsl.c`" `"$root\src\render\texture_format.c`" `"$root\src\render\psh_hlsl.c`" `"$root\src\render\renderer.c`" `"$root\src\render\draw_common.c`" `"$root\src\render\replacements.c`" d3d11.lib d3dcompiler.lib"
cmd /c "`"$vcvars`" >nul 2>&1 && $cl"
if ($LASTEXITCODE -ne 0) { throw 'compile failed' }

# Your replacement textures, as the game is started with them.
$mods = Join-Path $root 'mods\textures'
if (-not $env:QPR2_TEXTURES -and (Test-Path $mods)) { $env:QPR2_TEXTURES = $mods }

& "$build\replay.exe" $Recording $Picture $Scale
exit $LASTEXITCODE
