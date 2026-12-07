"""Check symbols/graphics.csv against your own default.xbe.

Catches wrong addresses, missing functions, wrong argument counts and GPU
commands that are not in the code. It cannot prove a name is right.
"""
import csv, sys

import capstone

import xbe_disasm as x


def main():
    funcs = x.load_functions()
    called = x.graphics_calls(funcs)
    rows = list(csv.DictReader((x.ROOT / "symbols" / "graphics.csv").open(encoding="utf-8")))
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.detail = True
    problems = []
    listed = [int(r["address"], 16) for r in rows]
    names = [r["name"] for r in rows]
    problems += [f"{a:08X}: called by the game but not listed" for a in sorted(set(called) - set(listed))]
    problems += [f"{a:08X}: listed but the game does not call it" for a in sorted(set(listed) - set(called))]
    problems += [f"duplicate name {n}" for n in sorted({n for n in names if names.count(n) > 1})]
    checked_args = checked_methods = 0
    for row in rows:
        address = int(row["address"], 16)
        if address not in funcs:
            problems.append(f"{address:08X}: not a function start")
            continue
        code = list(md.disasm(x.read(address, funcs[address]["size"]), address))
        # Stack bytes removed by "ret N"; tail jumps have none to check.
        pops = {i.operands[0].imm if i.operands else 0 for i in code if i.mnemonic == "ret"}
        if pops:
            checked_args += 1
            if pops != {4 * int(row["stack_args"])}:
                problems.append(f"{address:08X} {row['name']}: code removes {sorted(pops)} bytes")
        constants = set()
        for i in code:
            for op in i.operands:
                if op.type == capstone.x86.X86_OP_IMM:
                    constants.add(op.imm & 0xFFFFFFFF)
                elif op.type == capstone.x86.X86_OP_MEM:
                    constants.add(op.mem.disp & 0xFFFFFFFF)
        for method in row["gpu_methods"].split():
            checked_methods += 1
            # Command word: count in bits 18-28, method in bits 0-12.
            if not any(c >> 18 and not c >> 30 & 2 and c & 0x1FFF == int(method, 16) for c in constants):
                problems.append(f"{address:08X} {row['name']}: GPU command {method} not in code")
    print(f"{len(rows)} names, {len(called)} functions called by the game, "
          f"{checked_args} argument counts and {checked_methods} GPU commands checked")
    for p in problems:
        print("  PROBLEM " + p)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
