# Builds every shader of the recorded frames for Vulkan, to see that the shader
# source Direct3D takes also builds as SPIR-V (docs\vulkan.md). Needs the Vulkan
# SDK. Without -Recordings it takes everything under logs\.
param([string[]]$Recordings, [ValidateSet('glslang', 'dxc')][string]$Compiler = 'glslang')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent

$sdk = $env:VULKAN_SDK
if (-not $sdk) {
    $sdk = Get-ChildItem C:\VulkanSDK -Directory -ErrorAction Ignore |
        Sort-Object Name | Select-Object -Last 1 -ExpandProperty FullName
}
if (-not $sdk) { throw 'The Vulkan SDK is not installed.' }

$build = Join-Path $root 'build-tools'
New-Item -ItemType Directory -Force $build | Out-Null
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -property installationPath
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
$sources = @("$PSScriptRoot\shader_dump.c", "$root\src\render\draw_common.c",
             "$root\src\render\vsh_hlsl.c", "$root\src\render\psh_hlsl.c") | ForEach-Object { "`"$_`"" }
cmd /c "`"$vcvars`" >nul 2>&1 && cl /nologo /O2 /W3 /D_CRT_SECURE_NO_WARNINGS /I `"$root\src\render`" /Fo`"$build\\`" /Fe`"$build\shader_dump.exe`" $sources"
if ($LASTEXITCODE -ne 0) { throw 'compile failed' }

if (-not $Recordings) {
    # recordings made before the current format start with another number
    $Recordings = Get-ChildItem "$root\logs" -Recurse -Filter *.qpr2 | Where-Object {
        $head = New-Object byte[] 4
        $f = [IO.File]::OpenRead($_.FullName); $null = $f.Read($head, 0, 4); $f.Close()
        [Text.Encoding]::ASCII.GetString($head) -eq 'QRP9'
    } | ForEach-Object FullName
}
if (-not $Recordings) { throw 'No recordings under logs\. See docs\native-renderer.md.' }

$out = Join-Path $root "logs\spirv\$Compiler"
if (Test-Path $out) { Get-ChildItem $out -File | Remove-Item }
New-Item -ItemType Directory -Force $out | Out-Null
& "$build\shader_dump.exe" $out $Recordings
if ($LASTEXITCODE -ne 0) { throw 'could not write the shaders' }

# One set of numbered slots: 0 the vertex shader's constants, 1 the per-draw
# values, 2 the vertex data, 3 the four textures, 7 their four samplers.
$failed = 0
$all = Get-ChildItem $out -Filter *.hlsl
$ErrorActionPreference = 'Continue'
foreach ($file in $all) {
    $stage = if ($file.Name -like '*.vert.hlsl') { 'vert' } else { 'frag' }
    $spv = $file.FullName -replace '\.hlsl$', '.spv'
    if ($Compiler -eq 'glslang') {
        $options = @('--quiet', '-D', '-V', '--target-env', 'vulkan1.1', '-S', $stage, '-e', 'main', '--hlsl-offsets',
                     '--shift-ssbo-binding', $stage, '2', '--shift-texture-binding', 'frag', '3',
                     '--shift-sampler-binding', 'frag', '7')
        if ($stage -eq 'vert') { $options += @('--shift-texture-binding', 'vert', '2', '--invert-y') }
        $said = & "$sdk\Bin\glslangValidator.exe" @options -o $spv $file.FullName | Out-String
    } else {
        $profile_ = if ($stage -eq 'vert') { 'vs_6_0' } else { 'ps_6_0' }
        $options = @('-spirv', '-fspv-target-env=vulkan1.1', '-fvk-use-dx-layout', '-T', $profile_, '-E', 'main')
        if ($stage -eq 'vert') { $options += @('-fvk-invert-y', '-fvk-t-shift', '2', '0') }
        else { $options += @('-fvk-t-shift', '3', '0', '-fvk-s-shift', '7', '0') }
        $said = & "$sdk\Bin\dxc.exe" @options -Fo $spv $file.FullName | Out-String
    }
    if ($LASTEXITCODE -eq 0) {
        $said = & "$sdk\Bin\spirv-val.exe" --target-env vulkan1.1 --scalar-block-layout $spv | Out-String
    }
    if ($LASTEXITCODE -ne 0) {
        $failed++
        if ($failed -le 3) { "$($file.Name):"; $said }
    }
}
"$Compiler built and checked $($all.Count - $failed) of $($all.Count) shaders"
if ($failed) { exit 1 }
