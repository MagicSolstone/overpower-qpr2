# The same race every time with nobody at the controller, so two builds or
# settings can be compared. It opens the game window for about two and a half
# minutes and prints a report (also saved in logs\).
#   powershell -ExecutionPolicy Bypass -File tools\bench_race.ps1 -Demo
# -Demo   the game's own demo mode: computer riders race while the camera follows
#         them, on Dunes Lagoon. The riders and what the camera shows differ a
#         little from run to run, so compare settings with two runs of each.
# Without -Demo: a scripted single race with the player's usual view. The rider
#         holds accelerate and does not steer, so the pack soon leaves them behind.
# -Light  switch off the extra profiling (processor sampling, audio and graphics
#         traces), so frame times and hitches are closer to a normal Play run.
# -Frozen the steadiest test: a scripted race whose simulation stops shortly after
#         the start, so every run draws the same scene. Compare the report's
#         "Steady scene" line. It does not include the cost of anything moving.
param(
    [switch]$Demo,
    [switch]$Frozen,
    [int]$FreezeAt = 1500,
    [ValidateRange(1, 5)][int]$Scale = 3,
    [int]$FrameRate = 120,
    [int]$Seconds = 150,
    [switch]$Shots,
    [switch]$Light,
    # Folder of <track>.scenery files (tools\make_scenery.py) to draw in the race.
    [string]$Scenery
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$profiling = 'RECOMP_CPU_SAMPLE', 'RECOMP_APU_TRACE', 'RECOMP_GAME_TIMING', 'RECOMP_GPU_GEOMETRY_PROFILE',
    'RECOMP_GPU_PROFILE', 'RECOMP_GPU_PROFILE_MATERIALS', 'RECOMP_GPU_PROFILE_SPREAD', 'RECOMP_RENDER_TIMING'
$names = 'RECOMP_PAD_SCRIPT', 'RECOMP_FILE_OVERLAY', 'RECOMP_RENDER_SCALE', 'RECOMP_GPU_COMPLETION_ASYNC',
    'QPR2_PHYSICS_RATE', 'RECOMP_FB_DUMP', 'QPR2_SCENERY', 'QPR2_BENCH_FREEZE'
if ($Light) {
    foreach ($name in $profiling) { Set-Item "Env:$name" '0' }
    $names += $profiling
}
if ($Scenery) { $env:QPR2_SCENERY = (Resolve-Path $Scenery).Path }
if ($Demo) {
    # The disc's developer settings file, with a short wait before the demo, no
    # intro films and the demo tracks taken in order (otherwise it picks one at
    # random). Made from your own copy and kept in the ignored logs\.
    $files = Join-Path $root 'logs\bench-demo\files'
    New-Item -ItemType Directory -Force $files | Out-Null
    $settings = Get-Content (Join-Path $root 'recomp\game\user.xml') -Raw
    $settings = $settings -replace 'mUseArchive="1"', 'mUseArchive="0"' `
        -replace 'mAttractModeTime="\d+"', 'mAttractModeTime="8"' -replace 'mPlayMovies="1"', 'mPlayMovies="0"' `
        -replace 'mDemoTrackRotate="0"', 'mDemoTrackRotate="1"'
    [IO.File]::WriteAllText((Join-Path $files 'user.xml'), $settings)
    $env:RECOMP_FILE_OVERLAY = $files
} elseif ($Frozen) {
    $env:RECOMP_PAD_SCRIPT = '15000:start,19000:start,24000:a,28000:a,32000:a,36000:a,40000:a,45000:a'
    $env:QPR2_BENCH_FREEZE = "$FreezeAt"
    if (-not $PSBoundParameters.ContainsKey('Seconds')) { $Seconds = 100 }
} else {
    $env:RECOMP_PAD_SCRIPT = '15000:start,19000:start,24000:a,28000:a,32000:a,36000:a,40000:a,45000:a,47000:a:90000'
}
$env:RECOMP_RENDER_SCALE = "$Scale"
$env:RECOMP_GPU_COMPLETION_ASYNC = '1'
$env:QPR2_PHYSICS_RATE = '120'
if ($Shots) {
    $folder = Join-Path $root "logs\shots-bench-$(Get-Date -Format HHmmss)"
    New-Item -ItemType Directory -Force $folder | Out-Null
    $env:RECOMP_FB_DUMP = Join-Path $folder 'f'
}
try {
    & (Join-Path $PSScriptRoot 'measure_race.ps1') -FrameRate $FrameRate -TimeoutSeconds $Seconds -NoLauncherSettings
} finally {
    foreach ($name in $names) { Remove-Item "Env:$name" -ErrorAction Ignore }
    if ($folder) { "Screenshots: $folder" }
}
