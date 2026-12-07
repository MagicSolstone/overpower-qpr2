"""Write PROGRESS.md and progress.html: how much of the game is decompiled.

A function counts only if it is listed in src/decomp/functions.def, which means
readable C replaces it in the running game. Needs the recomp's analysis output.
"""
import bisect, collections, datetime, html, json, re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ANALYSIS = ROOT / "recomp" / "analysis" / "disasm"
LIBRARY_SECTIONS = ("D3D", "D3DX", "XGRPH", "DSOUND", "XMV", "XPP")
RUNTIME_START = 0x0012B000   # C runtime and system code sit at the end of .text (likely)

funcs = {int(f["start"], 16): f for f in json.loads((ANALYSIS / "functions.json").read_text())}
done = {int(a, 16): (name, cat.strip()) for a, name, cat in re.findall(
    r"^DECOMP\(([0-9A-F]{8}),\s*(\w+),\s*([^)]+)\)", (ROOT / "src/decomp/functions.def").read_text(), re.M)}
unknown = sorted(set(done) - set(funcs))
if unknown:
    raise SystemExit("not function starts: " + ", ".join(f"{a:08X}" for a in unknown))

# Which library sections each game function calls: the only reliable first sort.
starts = sorted(funcs)
calls = collections.defaultdict(set)
game_called = set()          # targets that game code calls or jumps to
for x in json.loads((ANALYSIS / "xrefs.json").read_text()):
    i = bisect.bisect_right(starts, int(x["from"], 16)) - 1
    target = funcs.get(int(x["to"], 16))
    if i >= 0 and target:
        if funcs[starts[i]]["section"] == ".text":
            game_called.add(int(x["to"], 16))
        if x["type"] == "call":
            calls[starts[i]].add(target["section"])

def category(address):
    if address in done:
        return done[address][1]
    if address >= RUNTIME_START:
        return "C runtime and system"
    used = calls[address]
    if used & {"D3D", "D3DX", "XGRPH"}:
        return "Graphics"
    if "DSOUND" in used:
        return "Audio"
    if "XMV" in used:
        return "Video"
    if "XPP" in used:
        return "Input"
    return "Not sorted yet"

def tally(rows):
    table = collections.defaultdict(lambda: [0, 0, 0, 0])   # done, total, done bytes, total bytes
    for address, key in rows:
        t, size = table[key], funcs[address]["size"]
        t[1] += 1
        t[3] += size
        if address in done:
            t[0] += 1
            t[2] += size
    return table

game = tally((a, category(a)) for a, f in funcs.items() if f["section"] == ".text")
runtime = game.pop("C runtime and system")
library = tally((a, f["section"]) for a, f in funcs.items() if f["section"] in LIBRARY_SECTIONS)
total = [sum(v[i] for v in game.values()) for i in range(4)]
order = sorted(game, key=lambda k: (k == "Not sorted yet", -game[k][3]))
percent = lambda v: 100.0 * v[2] / v[3] if v[3] else 0.0
# Only these can be listed in full today. Other categories are assigned by hand as
# functions are understood, so how many belong to them is not yet known.
COUNTABLE = {"Graphics", "Audio", "Video", "Input", "Not sorted yet"}
known = lambda k: k in COUNTABLE or k.startswith("**") or k == "All game code" or k in LIBRARY_SECTIONS or k.startswith("C runtime")
today = datetime.date.today().isoformat()

def bar(v, width=30):
    n = int(percent(v) * width / 100)
    if v[0] and not n:
        n = 1        # show that something is done
    return "█" * n + "░" * (width - n)

def md_row(label, v):
    if not known(label):
        return f"| {label} | total not yet known | | {v[0]:,} done | {v[2]:,} done |"
    return f"| {label} | `{bar(v)}` | {percent(v):.2f}% | {v[0]:,} / {v[1]:,} | {v[2]:,} / {v[3]:,} |"

# Identified is not decompiled: these are Microsoft functions we have named.
names = ROOT / "symbols" / "graphics.csv"
named = len(names.read_text(encoding="utf-8").strip().splitlines()) - 1 if names.is_file() else 0
interface = sum(1 for a in funcs if any(
    funcs[a]["section"] == s for s in ("D3D", "D3DX", "XGRPH")) and a in game_called)

head = ["| Category | Progress | Bytes done | Functions | Bytes |", "|---|---|---|---|---|"]
lines = ["# Decompilation progress", "", f"Updated {today} by `tools\\progress.py`. Do not edit by hand.", "",
         "## Game code", ""] + head + [md_row("**All game code**", total)] + [md_row(k, game[k]) for k in order]
lines += ["", "Categories are a first sort by which Microsoft library a function calls. Riders,",
          "ATVs, physics, maps, AI and menus are inside \"Not sorted yet\" until identified.",
          "", "## Graphics interface identified", "",
          f"{named} of {interface} Microsoft graphics functions the game calls are named in",
          "[symbols/graphics.csv](symbols/graphics.csv). Naming is not decompiling, so",
          "they do not count above.",
          "", "## Microsoft code (not part of the goal)", ""] + head
lines += [md_row("C runtime and system (by address, likely)", runtime)]
lines += [md_row(k, library[k]) for k in LIBRARY_SECTIONS if k in library]
lines += ["", "## Decompiled functions", "", "| Address | Name | Category |", "|---|---|---|"]
lines += [f"| `0x{a:08X}` | `{n}` | {c} |" for a, (n, c) in sorted(done.items())]
(ROOT / "PROGRESS.md").write_text("\n".join(lines) + "\n", encoding="utf-8")

def html_row(label, v, cls=""):
    if not known(label):
        return (f'<div class="row"><span class="name">{html.escape(label)}</span><span class="count">total not yet known</span>'
                f'<span class="pct"></span><span class="count">{v[0]:,} functions done</span></div>')
    width = max(percent(v), 0.6 if v[0] else 0)
    return (f'<div class="row {cls}"><span class="name">{html.escape(label)}</span>'
            f'<span class="track"><span class="fill" style="width:{width:.2f}%"></span></span>'
            f'<span class="pct">{percent(v):.2f}%</span><span class="count">{v[0]:,} / {v[1]:,} functions</span></div>')

page = f"""<!doctype html><html lang="en"><meta charset="utf-8"><title>QPR2 decompilation progress</title>
<style>
body{{font:15px system-ui,sans-serif;max-width:900px;margin:2rem auto;padding:0 1rem;background:#15171c;color:#e8e8ea}}
.row{{display:grid;grid-template-columns:12rem 1fr 4.5rem 11rem;gap:.8rem;align-items:center;margin:.45rem 0}}
.track{{background:#2b2f38;border-radius:6px;height:14px;overflow:hidden}}
.fill{{display:block;height:100%;background:#ff8a1f}}
.pct{{text-align:right;font-variant-numeric:tabular-nums}} .count{{color:#9a9ea8;font-size:13px}}
.all{{font-weight:600;margin-bottom:1.2rem}} .all .track{{height:22px}}
</style>
<h1>QPR2 decompilation progress</h1><p>Updated {today}. Percentages are by code size.</p>
{html_row("All game code", total, "all")}
{"".join(html_row(k, game[k]) for k in order)}
<h2>Graphics interface identified</h2>
<p class="count">Microsoft functions the game calls that now have names. Not counted above.</p>
<div class="row"><span class="name">Named</span><span class="track"><span class="fill" style="width:{100 * named / interface:.2f}%"></span></span><span class="pct">{100 * named / interface:.0f}%</span><span class="count">{named} / {interface} functions</span></div>
</html>"""
(ROOT / "progress.html").write_text(page, encoding="utf-8")
print(f"game code: {total[0]}/{total[1]} functions, {total[2]:,}/{total[3]:,} bytes ({percent(total):.2f}%)")
for k in order:
    print(f"  {k:22} {game[k][0]:>4}/{game[k][1]:<5} {percent(game[k]):6.2f}%" if known(k) else f"  {k:22} {game[k][0]:>4} done (total unknown)")
