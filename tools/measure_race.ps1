# Measures where the time goes while you drive. Run it, race in the pack, then
# close the game window. A report is printed and saved in logs\.
#   powershell -ExecutionPolicy Bypass -File tools\measure_race.ps1
# Your launcher settings (resolution and so on) are used. The frame rate is set
# here so that a 60 fps limit does not hide how long frames take. The recording
# itself slows the game somewhat.
param(
    [int]$FrameRate = 120,
    [int]$TimeoutSeconds = 0,
    [switch]$NoLauncherSettings
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$recomp = Join-Path $root 'recomp'
if (Get-Process qpr2_recomp -ErrorAction Ignore) { throw 'The game is already running. Close it first.' }
New-Item -ItemType Directory -Force (Join-Path $root 'logs') | Out-Null
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$gpuRaw = Join-Path $root "logs\gpu-$stamp.raw.csv"
$gpuFile = Join-Path $root "logs\gpu-$stamp.csv"
$report = Join-Path $root "logs\race-report-$stamp.txt"

$monitor = $null
if (Get-Command nvidia-smi -ErrorAction Ignore) {
    $monitor = Start-Process nvidia-smi -PassThru -WindowStyle Hidden -RedirectStandardOutput $gpuRaw `
        -ArgumentList '--query-gpu=timestamp,utilization.gpu,clocks.sm', '--format=csv,noheader', '-lms', '500'
}
$before = Get-Date
$env:QPR2_FRAME_RATE = "$FrameRate"
$arguments = @('-ExecutionPolicy', 'Bypass', '-File', '.\rebuild-and-run.ps1', '-Mode', 'Benchmark')
if ($TimeoutSeconds) { $arguments += '-TimeoutSeconds', "$TimeoutSeconds" }
if ($NoLauncherSettings) { $arguments += '-NoLauncherSettings' }
$started = $null
try {
    $run = Start-Process powershell -PassThru -NoNewWindow -WorkingDirectory $recomp -ArgumentList $arguments
    while (-not $run.HasExited) {
        if (-not $started) {
            $game = Get-Process qpr2_recomp -ErrorAction Ignore | Select-Object -First 1
            if ($game) { $started = $game.StartTime }
        }
        Start-Sleep -Milliseconds 500
    }
} finally {
    Remove-Item Env:QPR2_FRAME_RATE -ErrorAction Ignore
    if ($monitor -and -not $monitor.HasExited) { Stop-Process -Id $monitor.Id -Force }
}

$log = Get-ChildItem (Join-Path $recomp 'logs') -Directory |
    Where-Object { $_.CreationTime -ge $before -and (Test-Path (Join-Path $_.FullName 'frame-profile.csv')) } |
    Sort-Object CreationTime | Select-Object -Last 1
if (-not $log) { throw 'No frame record was written. Did the game start?' }
$extra = @()
if ($started -and (Test-Path $gpuRaw)) {
    @($started.ToString('yyyy-MM-ddTHH:mm:ss.fff')) + (Get-Content $gpuRaw) | Set-Content -Encoding utf8 $gpuFile
    Remove-Item $gpuRaw
    $extra = @($gpuFile)
}

$python = "$env:LOCALAPPDATA\Programs\Python\Python312\python.exe"
if (-not (Test-Path $python)) { $python = 'py' }
$text = & $python (Join-Path $PSScriptRoot 'race_report.py') $log.FullName @extra
$settings = (Get-Content (Join-Path $log.FullName 'run.json') -Raw | ConvertFrom-Json).environment
$used = foreach ($name in 'RECOMP_RENDER_SCALE', 'RECOMP_VIDEO_ASPECT', 'RECOMP_FULLSCREEN', 'RECOMP_RT_SHADOWS') {
    if ($settings.$name) { "$name=$($settings.$name)" }
}
@("Frame rate setting: $FrameRate   $($used -join '  ')") + $text | Set-Content -Encoding utf8 $report
Get-Content $report
"`nSaved to $report"
