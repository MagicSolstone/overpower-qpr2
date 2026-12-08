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

# A frozen race draws the same scene to the end (bench_race.ps1 -Frozen); only a
# few effects keep animating.
tail = frames[-2000:]
counts = sorted(number(r["draw_requests"]) for r in tail)
middle = counts[len(counts) // 2] if len(tail) == 2000 else 0
if middle >= 400 and sum(abs(d - middle) <= 0.03 * middle for d in counts) >= 1900:
    times = sorted(number(r["frame_ms"]) for r in tail)
    print(f"\nSteady scene: last 2000 frames, about {middle:.0f} draws, "
          f"median {times[1000]:.2f} ms, 95th percentile {times[1900]:.2f} ms")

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

# The renderer's own timers for each draw. It times about 1 draw in 64 and prints
# the totals just before the FRAME-PACING line of the same five seconds.
PHASES = ["mesh", "bounds", "resident", "reserve", "bookkeeping"]
parts, first, seen_now = [], 0, {}
for line in (run / "run.stderr.log").read_text(errors="replace").splitlines():
    match = re.match(r"\[GPU-GEOMETRY-CPU\] .*?phase=(\S+) outcome=(\S+) calls=(\d+) "
                     r"samples=(\d+) sample_ms=([\d.]+)", line)
    if match:
        phase, outcome, calls, samples, ms = match.groups()
        if int(samples):
            seen_now[phase] = seen_now.get(phase, 0.0) + int(calls) * float(ms) / int(samples)
        seen_now[phase, outcome] = seen_now.get((phase, outcome), 0) + int(calls)
        continue
    match = re.match(r"\[FRAME-PACING\] intervals=(\d+)", line)
    if match:
        count = int(match[1])
        draws = mean(number(r["draw_requests"]) for r in rows[first:first + count])
        parts.append((draws, count, seen_now))
        first, seen_now = first + count, {}

if any(w[2] for w in parts):
    print("\nPer-draw work on the renderer thread, milliseconds per frame (estimated from samples)")
    print(f"{'draws':>10} {'all of it':>10} " + " ".join(f"{p:>11}" for p in PHASES) +
          f" {'mesh rebuilt':>13} {'re-uploaded':>12}")
    for low, high in BANDS:
        group = [w for w in parts if low <= w[0] < high and w[1] >= 100 and w[2]]
        if not group:
            continue
        frames_in = sum(w[1] for w in group)

        def total(key):
            return sum(w[2].get(key, 0) for w in group)

        def share(phase, part, whole):
            return 100 * total((phase, part)) / max(1, sum(total((phase, o)) for o in whole))

        print(f"{band_name(low, high):>10} {total('total') / frames_in:>10.1f} " +
              " ".join(f"{total(p) / frames_in:>11.1f}" for p in PHASES) +
              f" {share('mesh', 'built', ['hit', 'built']):>12.0f}%"
              f" {share('resident', 'uploaded', ['reused', 'uploaded']):>11.0f}%")

# "reserve" above, split further. These are totals already scaled up from samples.
STEPS = ["preflight", "target", "dependencies", "texture", "state", "queue"]
splits, first, seen_now = [], 0, {}
for line in (run / "run.stderr.log").read_text(errors="replace").splitlines():
    if line.startswith("[GPU-RESERVE-CPU]"):
        for name, value in re.findall(r"(\w+)_est_ms=([\d.]+)", line):
            seen_now[name] = seen_now.get(name, 0.0) + float(value)
        continue
    match = re.match(r"\[FRAME-PACING\] intervals=(\d+)", line)
    if match:
        count = int(match[1])
        draws = mean(number(r["draw_requests"]) for r in rows[first:first + count])
        splits.append((draws, count, seen_now))
        first, seen_now = first + count, {}

if any(w[2] for w in splits):
    print("\nThe 'reserve' column split up, milliseconds per frame")
    print(f"{'draws':>10} " + " ".join(f"{s:>13}" for s in STEPS))
    for low, high in BANDS:
        group = [w for w in splits if low <= w[0] < high and w[1] >= 100 and w[2]]
        if group:
            frames_in = sum(w[1] for w in group)
            print(f"{band_name(low, high):>10} " + " ".join(
                f"{sum(w[2].get(s, 0.0) for w in group) / frames_in:>13.1f}" for s in STEPS))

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
