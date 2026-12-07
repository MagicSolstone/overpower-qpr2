# Translates the saved vertex shaders and compares them with the runtime's
# interpreter on your graphics card. Save the shaders first (docs\renderer.md).
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$shaders = @(Get-ChildItem (Join-Path $root 'logs\shaders\vs_*.bin') -ErrorAction Ignore)
if (-not $shaders) { throw 'No saved shaders in logs\shaders. See docs\renderer.md.' }
$build = Join-Path $root 'build-tools'
New-Item -ItemType Directory -Force $build | Out-Null
$kernel = Join-Path $root 'recomp\third_party\xboxrecomp\src\kernel'

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -property installationPath
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
$sources = @("$PSScriptRoot\shader_test.c", "$root\src\render\vsh_hlsl.c", "$kernel\nv2a_vsh_interp.c") |
    ForEach-Object { "`"$_`"" }
$cl = "cl /nologo /O2 /W2 /D_CRT_SECURE_NO_WARNINGS /DNV2A_QPR2_NATIVE_VSH_HEADER_PRESENT=0 " +
      "/I `"$root\src\render`" /I `"$kernel`" /Fo`"$build\\`" /Fe`"$build\shader_test.exe`" " +
      "$($sources -join ' ') d3d11.lib d3dcompiler.lib"
cmd /c "`"$vcvars`" >nul 2>&1 && $cl"
if ($LASTEXITCODE -ne 0) { throw 'compile failed' }

& "$build\shader_test.exe" $shaders.FullName
exit $LASTEXITCODE
