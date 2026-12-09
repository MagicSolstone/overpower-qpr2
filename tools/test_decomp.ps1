# Builds the 32-bit comparison test and runs it against your default.xbe.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$out = Join-Path $root 'build-test'
New-Item -ItemType Directory -Force $out | Out-Null

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -products * -latest -property installationPath
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars32.bat'

$sources = @("$PSScriptRoot\decomp_oracle.c", "$root\src\decomp\math.c", "$root\src\decomp\string.c") |
    ForEach-Object { "`"$_`"" }
$cl = "cl /nologo /O2 /fp:precise /W3 /D_CRT_SECURE_NO_WARNINGS /I `"$root\src\decomp`" " +
      "/Fo`"$out\\`" /Fe`"$out\decomp_oracle.exe`" $($sources -join ' ')"
cmd /c "`"$vcvars`" >nul 2>&1 && $cl"
if ($LASTEXITCODE -ne 0) { throw 'compile failed' }

& "$out\decomp_oracle.exe" (Join-Path $root 'recomp\game\default.xbe')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

# Graphics layer: linked over the game's addresses so its globals work.
$sources = @("$PSScriptRoot\gfx_oracle.c", "$root\src\decomp\gfx_state.c", "$root\src\decomp\gfx_blend.c", "$root\src\decomp\mesh.c") |
    ForEach-Object { "`"$_`"" }
$cl = "cl /nologo /O2 /W3 /D_CRT_SECURE_NO_WARNINGS /I `"$root\src\decomp`" " +
      "/Fo`"$out\\`" /Fe`"$out\gfx_oracle.exe`" $($sources -join ' ') `"$out\gfx_space.obj`" /link /BASE:0x10000 /FIXED /DYNAMICBASE:NO /INCREMENTAL:NO"
cmd /c "`"$vcvars`" >nul 2>&1 && ml /nologo /c /Fo`"$out\gfx_space.obj`" `"$PSScriptRoot\gfx_space.asm`" && $cl"
if ($LASTEXITCODE -ne 0) { throw 'compile failed' }

& "$out\gfx_oracle.exe" (Join-Path $root 'recomp\game\default.xbe')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

# Frame timing, linked the same way.
$cl = "cl /nologo /O2 /fp:precise /W3 /D_CRT_SECURE_NO_WARNINGS /I `"$root\src\decomp`" " +
      "/Fo`"$out\\`" /Fe`"$out\timing_oracle.exe`" `"$PSScriptRoot\timing_oracle.c`" `"$root\src\decomp\timing.c`" `"$out\gfx_space.obj`" /link /BASE:0x10000 /FIXED /DYNAMICBASE:NO /INCREMENTAL:NO"
cmd /c "`"$vcvars`" >nul 2>&1 && $cl"
if ($LASTEXITCODE -ne 0) { throw 'compile failed' }

& "$out\timing_oracle.exe" (Join-Path $root 'recomp\game\default.xbe')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
# Physics, linked the same way.
$cl = "cl /nologo /O2 /fp:precise /W3 /D_CRT_SECURE_NO_WARNINGS /I `"$root\src\decomp`" " +
      "/Fo`"$out\\`" /Fe`"$out\physics_oracle.exe`" `"$PSScriptRoot\physics_oracle.c`" `"$root\src\decomp\physics.c`" `"$out\gfx_space.obj`" /link /BASE:0x10000 /FIXED /DYNAMICBASE:NO /INCREMENTAL:NO"
cmd /c "`"$vcvars`" >nul 2>&1 && $cl"
if ($LASTEXITCODE -ne 0) { throw 'compile failed' }

& "$out\physics_oracle.exe" (Join-Path $root 'recomp\game\default.xbe')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

# Refresh the progress bars once everything matches.
$python = "$env:LOCALAPPDATA\Programs\Python\Python312\python.exe"
if (-not (Test-Path $python)) { $python = 'py' }
& $python "$PSScriptRoot\progress.py"
exit $LASTEXITCODE
