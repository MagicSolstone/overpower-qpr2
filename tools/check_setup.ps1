# Reports which prerequisites and game files are present. Changes nothing.
param([string]$Xbe = (Join-Path $PSScriptRoot '..\recomp\game\default.xbe'))

$expected = '1e3c2fcebf62709f2f867da846942470ef3455da6c46a0f3eb2f18aec93bd22f'
$script:missing = 0

function Write-Check($Name, $Ok, $Detail) {
    if ($Ok) { $state = 'OK     ' } else { $state = 'MISSING'; $script:missing++ }
    "$state $Name $Detail"
}

function Get-ToolVersion($Command, $Pattern) {
    if (-not (Get-Command $Command -ErrorAction SilentlyContinue)) { return $null }
    $out = try { & $Command --version 2>$null | Out-String } catch { '' }
    if ($out -match $Pattern) { return [version]$Matches[1] }
    return $null
}

$git = Get-ToolVersion 'git' 'git version (\d+\.\d+\.\d+)'
Write-Check 'Git' ($null -ne $git) $git

# The Microsoft Store "python" alias prints no version, so it counts as missing.
$py = Get-ToolVersion 'py' 'Python (\d+\.\d+\.\d+)'
if (-not $py) { $py = Get-ToolVersion 'python' 'Python (\d+\.\d+\.\d+)' }
Write-Check 'Python 3.10+' ($py -and $py -ge [version]'3.10') $py

$cmake = Get-ToolVersion 'cmake' 'cmake version (\d+\.\d+\.\d+)'
Write-Check 'CMake 3.20+' ($cmake -and $cmake -ge [version]'3.20') $cmake

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = $null
if (Test-Path $vswhere) {
    $vs = & $vswhere -products * -version '[17.0,18.0)' `
        -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
}
Write-Check 'Visual Studio 2022 C++' ([bool]$vs) $vs

if (Test-Path $Xbe) {
    $hash = (Get-FileHash $Xbe -Algorithm SHA256).Hash.ToLower()
    if ($hash -eq $expected) { Write-Check 'default.xbe' $true '(matches target build)' }
    else { Write-Check 'default.xbe' $false "(different release, SHA-256 $hash)" }
} else {
    Write-Check 'default.xbe' $false "(not found at $Xbe)"
}

"`n$script:missing item(s) missing."
exit $script:missing
