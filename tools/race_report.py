"""Summarise one Benchmark run: where the time goes in busy frames.

    py -3 tools\\race_report.py <run log folder> [gpu.csv]

Frames are grouped by how many draws they ask for, so crowded moments can be
compared with quiet ones. `gpu.csv` is the output of nvidia-smi
(timestamp, utilization.gpu, clocks.sm) recorded by measure_race.ps1, with the
game's start time on its first line.
"""
import csv
import datetime
import re
import sys
from pathlib import Path

BANDS = [(1, 400), (400, 700), (700, 1000), (1000, 1300), (1300, 10**9)]
WAITS = ["completion_map_ms", "queued_map_ms", "current_map_ms", "report_map_ms"]
WORK = ["upload_ms", "geometry_submit_ms", "raster_submit_ms", "target_bind_ms", "publication_ms"]
THREADS = ["guest-main", "fifo-executor", "gpu-helper", "presenter"]


def number(text):
    try:
        return float(text)
    except (TypeError, ValueError):
        return 0.0


def mean(values):
    values = list(values)
    return sum(values) / len(values) if values else 0.0


def band_name(low, high):
    return f"{low}+" if high >= 10**9 else f"{low}-{high - 1}"


def band_of(draws):
    return next((b for b in BANDS if b[0] <= draws < b[1]), None)


run = Path(sys.argv[1])
with open(run / "frame-profile.csv", newline="") as f:
    rows = list(csv.DictReader(f))
frames = [r for r in rows if number(r["frame_ms"]) and not r["excluded"]
          and number(r["frame_ms"]) < 200]

print(f"Run: {run.name}   frames: {len(frames)}")
print("\nFrames grouped by draws requested (milliseconds are means per frame)")
print(f"{'draws':>10} {'frames':>7} {'frame':>7} {'<=8.4':>6} {'<=16.7':>7} "
      f"{'renderer':>9} {'GPU waits':>10} {'submit etc':>11} {'game waiting':>13}")
for low, high in BANDS:
    group = [r for r in frames if low <= number(r["draw_requests"]) < high]
    if len(group) < 30:
        continue
    times = [number(r["frame_ms"]) for r in group]
    print(f"{band_name(low, high):>10} {len(group):>7} {mean(times):>7.1f} "
          f"{100 * mean(t <= 8.4 for t in times):>5.0f}% {100 * mean(t <= 16.7 for t in times):>6.0f}% "
          f"{mean(number(r['fifo_ms']) for r in group):>9.1f} "
          f"{mean(sum(number(r[k]) for k in WAITS) for r in group):>10.1f} "
          f"{mean(sum(number(r[k]) for k in WORK) for r in group):>11.1f} "
          f"{mean(number(r.get('guest_fence_wait_ms')) for r in group):>13.1f}")

# Processor time per thread. The log prints a block of THREAD-CPU lines and
# then FRAME-PACING for the same five seconds.
windows, cpu, first = [], {}, 0
for line in (run / "run.stderr.log").read_text(errors="replace").splitlines():
    match = re.match(r"\[THREAD-CPU\] role=(\S+).*?cpu_ms=([\d.]+)", line)
    if match:
        cpu[match[1]] = cpu.get(match[1], 0.0) + float(match[2])
        continue
    match = re.match(r"\[FRAME-PACING\] intervals=(\d+)", line)
    if match:
        count = int(match[1])
        draws = mean(number(r["draw_requests"]) for r in rows[first:first + count])
        windows.append((draws, count, cpu))
        first, cpu = first + count, {}

print("\nProcessor time per frame, milliseconds (5-second stretches)")
print(f"{'draws':>10} {'stretches':>10} " + " ".join(f"{t:>14}" for t in THREADS))
for low, high in BANDS:
    group = [w for w in windows if low <= w[0] < high and w[1] >= 100]   # not loading
    if group:
        print(f"{band_name(low, high):>10} {len(group):>10} " + " ".join(
            f"{mean(w[2].get(t, 0.0) / w[1] for w in group):>14.1f}" for t in THREADS))

# Graphics card load, matched to frames by time.
gpu_file = Path(sys.argv[2]) if len(sys.argv) > 2 else None
if gpu_file and gpu_file.exists():
    lines = gpu_file.read_text(encoding="utf-8-sig", errors="replace").splitlines()
    start = datetime.datetime.fromisoformat(lines[0].strip())
    seen = {}
    times = [(number(r["flip_ns"]) / 1e9, number(r["draw_requests"])) for r in rows]
    index = 0
    for line in lines[1:]:
        parts = [p.strip() for p in line.split(",")]
        if len(parts) < 3:
            continue
        try:
            when = datetime.datetime.strptime(parts[0], "%Y/%m/%d %H:%M:%S.%f")
        except ValueError:
            continue
        seconds = (when - start).total_seconds()
        while index + 1 < len(times) and times[index + 1][0] <= seconds:
            index += 1
        if not 0 <= seconds <= times[-1][0]:
            continue
        band = band_of(mean(d for _, d in times[max(0, index - 30):index + 1]))
        if band:
            seen.setdefault(band, []).append((number(parts[1].split()[0]), number(parts[2].split()[0])))
    print("\nGraphics card")
    print(f"{'draws':>10} {'samples':>8} {'busy':>6} {'clock MHz':>10}")
    for band in BANDS:
        if band in seen:
            print(f"{band_name(*band):>10} {len(seen[band]):>8} "
                  f"{mean(s[0] for s in seen[band]):>5.0f}% {mean(s[1] for s in seen[band]):>10.0f}")
else:
    print("\nNo graphics card record.")
