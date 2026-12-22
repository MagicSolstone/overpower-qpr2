# Builds tools\replay.c and replays a recorded frame (docs\native-renderer.md).
# -Vulkan uses the Vulkan renderer instead (docs\vulkan.md; needs the SDK).
param([string]$Recording, [string]$Picture, [int]$Scale = 3, [switch]$Vulkan)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
if (-not $Recording) { $Recording = Join-Path $root 'logs\capture\frozen.qpr2' }
if (-not $Picture) {
    $Picture = Join-Path $root $(if ($Vulkan) { 'logs\capture\replay-vk.bmp' } else { 'logs\capture\replay.bmp' })
}
if (-not (Test-Path $Recording)) { throw "No recording at $Recording. See docs\native-renderer.md." }
$build = Join-Path $root 'build-tools'
New-Item -ItemType Directory -Force $build | Out-Null

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -property installationPath
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
$render = "$root\src\render"
$common = @('vsh_hlsl.c', 'texture_format.c', 'psh_hlsl.c', 'draw_common.c', 'replacements.c') |
    ForEach-Object { "$render\$_" }
if ($Vulkan) {
    $sdk = $env:VULKAN_SDK
    if (-not $sdk) {
        $sdk = Get-ChildItem C:\VulkanSDK -Directory -ErrorAction Ignore |
            Sort-Object Name | Select-Object -Last 1 -ExpandProperty FullName
    }
    if (-not $sdk) { throw 'The Vulkan SDK is not installed.' }
    $name = 'replay_vk'
    $sources = @("$PSScriptRoot\replay_vk.c", "$render\vulkan\vk_renderer.c", "$render\vulkan\vk_shaders.c",
                 "$render\vulkan\vk_entry_point.cpp", "$render\ground_camera.c") + $common
    $extra = "/MD /I `"$sdk\Include`""
    $libraries = @('vulkan-1', 'glslang', 'glslang-default-resource-limits', 'SPIRV', 'SPIRV-Tools', 'SPIRV-Tools-opt',
                   'MachineIndependent', 'GenericCodeGen', 'OSDependent') | ForEach-Object { "`"$sdk\Lib\$_.lib`"" }
} else {
    $name = 'replay'
    $sources = @("$PSScriptRoot\replay.c", "$render\renderer.c") + $common
    $extra = ''
    $libraries = @('d3d11.lib', 'd3dcompiler.lib')
}
$objects = Join-Path $build $name
New-Item -ItemType Directory -Force $objects | Out-Null
$quoted = ($sources | ForEach-Object { '"' + $_ + '"' }) -join ' '
$cl = "cl /nologo /O2 /W3 /D_CRT_SECURE_NO_WARNINGS $extra /I `"$render`" /Fo`"$objects\\`" " +
      "/Fe`"$build\$name.exe`" $quoted $($libraries -join ' ')"
cmd /c "`"$vcvars`" >nul 2>&1 && $cl"
if ($LASTEXITCODE -ne 0) { throw 'compile failed' }

# Your replacement textures, as the game is started with them.
$mods = Join-Path $root 'mods\textures'
if (-not $env:QPR2_TEXTURES -and (Test-Path $mods)) { $env:QPR2_TEXTURES = $mods }

& "$build\$name.exe" $Recording $Picture $Scale
exit $LASTEXITCODE
