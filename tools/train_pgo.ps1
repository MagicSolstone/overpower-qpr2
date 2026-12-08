# Profile-guided optimisation: makes the renderer and runtime faster by rebuilding
# them around what a real race uses. Takes about 12 minutes; the game window opens
# and runs demo races by itself. Run it again after the renderer's code changes.
#   powershell -ExecutionPolicy Bypass -File tools\train_pgo.ps1
#   powershell -ExecutionPolicy Bypass -File tools\train_pgo.ps1 -Off   (ordinary build again)
# The record is kept in recomp\pgo, outside the repository.
param(
    # Length of the recorded demo run. It moves on to another track after each race.
    [ValidateRange(60, 1800)][int]$Seconds = 480,
    [switch]$Off
)
$ErrorActionPreference = 'Stop'
$recomp = Join-Path (Split-Path $PSScriptRoot -Parent) 'recomp'
$build = Join-Path $recomp 'build-clean-v1'
if (Get-Process qpr2_recomp -ErrorAction Ignore) { throw 'The game is already running. Close it first.' }
if (-not (Test-Path $build)) { throw 'Build the game once first (the launcher does this).' }

function Set-Mode([string]$mode) {
    cmake -S $recomp -B $build "-DQPR2_PGO=$mode" | Out-Null
    if ($LASTEXITCODE) { throw "cmake failed" }
}
function Build-Game {
    & powershell -ExecutionPolicy Bypass -File (Join-Path $recomp 'rebuild-and-run.ps1') -Mode Benchmark -BuildOnly | Out-Null
    if ($LASTEXITCODE) { throw "The build failed; see the newest folder in recomp\logs." }
}

if ($Off) {
    Set-Mode OFF
    Build-Game
    'Ordinary build restored.'
    return
}

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$sweep = & $vswhere -latest -products * -find 'VC\Tools\MSVC\*\bin\Hostx64\x64\pgosweep.exe' | Select-Object -Last 1
if (-not $sweep) { throw 'pgosweep.exe not found in the Visual Studio C++ tools.' }
$record = Join-Path $recomp 'pgo'

'Building the recording version...'
Set-Mode GEN
Build-Game
Copy-Item (Join-Path (Split-Path $sweep) 'pgort140.dll') (Join-Path $build 'Release') -Force
Remove-Item (Join-Path $record '*.pgc') -ErrorAction Ignore

"Recording $Seconds seconds of demo races..."
$run = Start-Process powershell -PassThru -WindowStyle Hidden -ArgumentList '-ExecutionPolicy', 'Bypass',
    '-File', "`"$(Join-Path $PSScriptRoot 'bench_race.ps1')`"", '-Demo', '-Seconds', $Seconds
$game = $null
while (-not $run.HasExited -and -not $game) { Start-Sleep 1; $game = Get-Process qpr2_recomp -ErrorAction Ignore }
if (-not $game) { Set-Mode OFF; throw 'The game did not start.' }
# The run ends by stopping the game, which loses the counts: collect them first.
$until = $game.StartTime.AddSeconds($Seconds - 15)
while ((Get-Date) -lt $until -and -not $game.HasExited) { Start-Sleep 2 }
if ($game.HasExited) { Set-Mode OFF; throw 'The game was closed before the record was collected.' }
& $sweep qpr2_recomp.exe (Join-Path $record 'qpr2!1.pgc') | Out-Null
$swept = $LASTEXITCODE
$run.WaitForExit()
if ($swept) { Set-Mode OFF; Build-Game; throw "Collecting the record failed ($swept)." }

'Rebuilding from the record...'
Set-Mode USE
Build-Game
'Done: this build now uses the record.'
