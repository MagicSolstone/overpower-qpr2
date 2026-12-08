"""Write src/render/d3d_hooks.c from symbols/graphics.csv.

The lifter calls `sub_XXXXXXXX_enter` at the top of the recompiled function, so
each named graphics function can be watched without being replaced. The lifter
finds these definitions by text, which is why they are written out one by one.
"""
import csv
from pathlib import Path

root = Path(__file__).resolve().parent.parent
with open(root / "symbols/graphics.csv", newline="") as f:
    rows = list(csv.DictReader(f))

out = ["/* Written by tools/gen_d3d_hooks.py from symbols/graphics.csv. Do not edit. */",
       '#include "d3d_trace.h"', "",
       f"const D3DFunction d3d_functions[] = {{"]
for r in rows:
    registers = r["registers"].split()
    out.append(f'    {{ "{r["name"]}", {int(r["stack_args"])}, '
               f'{int("ecx" in registers)}, {int("edx" in registers)} }},')
out += ["};", f"const int d3d_function_count = {len(rows)};", ""]
for i, r in enumerate(rows):
    out.append(f"void sub_{r['address']}_enter(void) {{ D3DTrace_Call({i}); }}")

# Menu functions watched for the custom track switch (custom_tracks.c). They
# are here because the lifter reads entry hooks from this one file.
out += ["",
        "/* the menus: a page being made, and a game mode starting */",
        '#include "custom_tracks.h"',
        "void sub_00037010_enter(void) { CustomTracks_Page(); }",
        "void sub_0011E860_enter(void) { CustomTracks_Mode(); }"]

target = root / "src/render/d3d_hooks.c"
target.parent.mkdir(parents=True, exist_ok=True)
target.write_text("\n".join(out) + "\n", encoding="utf-8")
print(f"{len(rows)} hooks written to {target.relative_to(root)}")
