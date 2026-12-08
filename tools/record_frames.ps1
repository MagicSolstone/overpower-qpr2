# Records frames at several moments of an automated run, replays each with our
# renderer and compares it with pictures of the same moment
# (docs\native-renderer.md). The game window opens for a few minutes.
#   powershell -ExecutionPolicy Bypass -File tools\record_frames.ps1 -Name demo -Demo -At "40,70,100"
# -Name   folder under logs\capture\ (recordings and pictures hold game data)
# -At     seconds after the game starts drawing, rising
# -Live         compare what the live renderer drew while the game ran, instead
# -ReplayOnly   replay and compare what an earlier run recorded, without the game
# Other switches are passed to tools\bench_race.ps1.
param(
    [Parameter(Mandatory)][string]$Name,
    [string]$At,
    [switch]$ReplayOnly,
    [switch]$Live,
    [switch]$Demo,
    [switch]$Frozen,
    [int]$FreezeAt = 1500,
    [int]$Seconds
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$folder = Join-Path $root "logs\capture\$Name"
$pictures = Join-Path $folder 'pictures'
$python = Get-Command py -ErrorAction Ignore
if (-not $python) { $python = Get-Item "$env:LOCALAPPDATA\Programs\Python\Python312\python.exe" }

if (-not $ReplayOnly) {
    if (-not $At) { throw 'Give the times to record with -At.' }
    if (Get-Process qpr2_recomp -ErrorAction Ignore) { throw 'The game is already running.' }
    New-Item -ItemType Directory -Force $pictures | Out-Null
    Get-ChildItem $folder -File | Remove-Item
    Get-ChildItem $pictures -File | Remove-Item

    $times = [int[]]($At -split ',| ' | Where-Object { $_ })
    if (-not $Seconds) { $Seconds = ($times | Measure-Object -Maximum).Maximum + 25 }
    $bench = @{ Seconds = $Seconds }
    if ($Demo) { $bench.Demo = $true }
    if ($Frozen) { $bench.Frozen = $true; $bench.FreezeAt = $FreezeAt }
    $env:QPR2_CAPTURE = Join-Path $folder 'frame.qpr2'
    $env:QPR2_CAPTURE_AT = $times -join ','
    $env:RECOMP_FB_DUMP = Join-Path $pictures 'f'
    $env:RECOMP_FB_DUMP_FLIPS = Join-Path $folder 'dump.flag'
    $env:RECOMP_PB_REPORT_MS = '1000000'
    if ($Live) { $env:QPR2_LIVE = '1' }
    try {
        & (Join-Path $PSScriptRoot 'bench_race.ps1') @bench | Out-Null
    } finally {
        Remove-Item Env:QPR2_CAPTURE, Env:QPR2_CAPTURE_AT, Env:RECOMP_FB_DUMP, Env:RECOMP_FB_DUMP_FLIPS,
            Env:RECOMP_PB_REPORT_MS, Env:QPR2_LIVE -ErrorAction Ignore
    }
    $run = Get-ChildItem (Join-Path $root 'recomp\logs') -Directory -Filter clean-v1-* |
        Sort-Object LastWriteTime | Select-Object -Last 1
    Select-String -Path (Join-Path $run.FullName 'run.stderr.log') -Pattern '^\[(CAPTURE|LIVE|RENDER)\]' | ForEach-Object { $_.Line }

}
Add-Type -AssemblyName System.Drawing
$made = if (Get-ChildItem $folder -Filter *.qpr2) { Get-ChildItem $folder -Filter *.qpr2 }
        else { Get-ChildItem $folder -Filter *.bmp | Where-Object Name -notmatch 'difference' }
foreach ($frame in $made) {
    $base = Join-Path $folder $frame.BaseName
    "== $($frame.BaseName)"
    if ($frame.Extension -eq '.qpr2') {
        & (Join-Path $PSScriptRoot 'replay.ps1') -Recording $frame.FullName -Picture "$base.bmp" |
            Select-String 'draws|not handled|processor|error|skipped' | ForEach-Object { $_.Line }
    }
    if (-not (Test-Path "$base.bmp")) { continue }
    $report = & $python.Source (Join-Path $PSScriptRoot 'compare_frames.py') $pictures "$base.bmp" "$base-difference.bmp"
    $report
    $closest = ($report | Select-String 'closest picture: (\S+)').Matches[0].Groups[1].Value
    # The game on the left, ours on the right.
    $a = [System.Drawing.Image]::FromFile((Join-Path $pictures $closest))
    $b = [System.Drawing.Image]::FromFile("$base.bmp")
    $c = New-Object System.Drawing.Bitmap(1292, 480)
    $g = [System.Drawing.Graphics]::FromImage($c)
    $g.Clear([System.Drawing.Color]::White)
    $g.DrawImage($a, 0, 0, 640, 480)
    $g.DrawImage($b, 652, 0, 640, 480)
    $g.Dispose(); $c.Save("$base-both.png", [System.Drawing.Imaging.ImageFormat]::Png)
    $c.Dispose(); $a.Dispose(); $b.Dispose()
}
