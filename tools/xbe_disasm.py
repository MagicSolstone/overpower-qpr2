"""Print disassembly of functions in your own default.xbe.

    python tools\xbe_disasm.py 00193BC0 001931B0
    python tools\xbe_disasm.py --graphics        (every graphics function the game calls)

Output is derived from the game: keep it out of the repository.
"""
import bisect, collections, json, struct, sys
from pathlib import Path

import capstone

ROOT = Path(__file__).resolve().parents[1]
XBE = (ROOT / "recomp" / "game" / "default.xbe").read_bytes()
ANALYSIS = ROOT / "recomp" / "analysis" / "disasm"
GRAPHICS = ("D3D", "D3DX", "XGRPH")


def sections():
    base, = struct.unpack_from("<I", XBE, 0x104)
    count, headers = struct.unpack_from("<II", XBE, 0x11C)
    for i in range(count):
        _, va, size, raw, raw_size = struct.unpack_from("<5I", XBE, headers - base + i * 56)
        yield va, size, raw, raw_size


SECTIONS = list(sections())


def read(address, length):
    for va, size, raw, raw_size in SECTIONS:
        if va <= address < va + size:
            offset = address - va
            return XBE[raw + offset:raw + min(offset + length, raw_size)]
    return b""


def load_functions():
    return {int(f["start"], 16): f for f in json.loads((ANALYSIS / "functions.json").read_text())}


def graphics_calls(funcs):
    """Graphics-library function -> list of game-code addresses that call it."""
    starts = sorted(funcs)
    sites = collections.defaultdict(list)
    for x in json.loads((ANALYSIS / "xrefs.json").read_text()):
        target = funcs.get(int(x["to"], 16))
        if not target or target["section"] not in GRAPHICS:
            continue
        source = int(x["from"], 16)
        i = bisect.bisect_right(starts, source) - 1
        if i >= 0 and funcs[starts[i]]["section"] == ".text":
            sites[int(x["to"], 16)].append(source)
    return sites


def main():
    funcs = load_functions()
    if sys.argv[1:] == ["--graphics"]:
        calls = graphics_calls(funcs)
        wanted = sorted(calls)
    else:
        calls = {}
        wanted = [int(a, 16) for a in sys.argv[1:]]
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    for address in wanted:
        f = funcs[address]
        print(f"== {address:08X} {f['section']} size={f['size']} sites={len(calls.get(address, []))}")
        print("; ".join(f"{i.mnemonic} {i.op_str}".strip().replace("dword ptr ", "").replace(" + ", "+")
                        for i in md.disasm(read(address, f["size"]), address)))


if __name__ == "__main__":
    main()
