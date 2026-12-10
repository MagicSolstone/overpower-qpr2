"""Read the rider's skeleton and rest pose (what is understood so far of the animation files).

    py -3 tools\\anim.py <ATV folder>          prints the bone tree

Files (see docs/animation-format.md):
  Characters\\Skeletons\\atvrider.skel   text: 31 bones, body parts, joints (hinges for arms, legs, neck)
  Characters\\<Rider>\\<RIDER>.bas       "BAS 1.02": the rest pose, 31 records of 32 bytes
  Animations\\*\\*.cuban                 "CUBAN 1.02": animations (header understood, data only partly)
"""
import struct
import sys
from pathlib import Path


def read_bas(data):
    """[(position, rotation quaternion x y z w, number of children)] in depth-first bone order."""
    if data[:8] != b"BAS 1.02":
        raise ValueError("not a .bas file")
    count = struct.unpack_from("<I", data, 12)[0]
    out = []
    for i in range(count):
        r = struct.unpack_from("<7fI", data, 16 + 32 * i)
        out.append((r[:3], r[3:7], r[7]))
    return out


def tree(bones):
    """[(bone, parent)] from the child counts (bones are stored depth-first)."""
    parents, stack = [], []
    for i, (_, _, children) in enumerate(bones):
        while stack and stack[-1][1] == 0:
            stack.pop()
        parent = stack[-1][0] if stack else -1
        if stack:
            stack[-1][1] -= 1
        parents.append(parent)
        stack.append([i, children])
    return parents


def read_skel(text):
    """Body parts and joints of a .skel text file: {'bones': n, 'parts': {name: [bones]}, 'joints': {name: (root, hinge, end)}}."""
    out, name, kind, mirror = {"bones": 0, "parts": {}, "joints": {}, "mirror": []}, None, None, []
    for line in text.replace("\r", "").split("\n"):
        line = line.strip()
        if line.startswith("#"):
            name = line[1:].strip()
        elif line.startswith("bones"):
            out["bones"] = int(line.split()[1])
        elif line.startswith("mirror"):
            a, b = line[6:].split(",")
            out["mirror"].append((int(a), int(b)))
        elif line.startswith("bodypart"):
            out["parts"][name] = []
        elif line.startswith("bone") and name in out["parts"]:
            out["parts"][name].append(int(line.split()[1]))
        elif line.startswith("joint"):
            out["joints"][name] = {}
        elif name in out["joints"] and line.split()[:1] in (["root"], ["hinge"], ["end"]):
            out["joints"][name][line.split()[0]] = int(line.split()[1])
    return out


if __name__ == "__main__":
    game = Path(sys.argv[1])
    bones = read_bas((game / "Characters" / "Male1" / "MALE1.bas").read_bytes())
    parents = tree(bones)
    depth = lambda i: 0 if parents[i] < 0 else 1 + depth(parents[i])
    for i, (p, _, _) in enumerate(bones):
        print("  " * depth(i) + f"{i}  ({p[0]:+.3f} {p[1]:+.3f} {p[2]:+.3f})")
    print(read_skel((game / "Characters" / "Skeletons" / "atvrider.skel").read_text("latin-1")))


# ---- .cuban animation files ---------------------------------------------------------------------
def read_cuban(data):
    """Header and the two palettes of a .cuban file.
    positions: A vectors (x, y, z), quaternions: B rotations (x, y, z, w); `tables` is the rest of the file
    (small bone/key index tables, not worked out yet)."""
    if data[:5] != b"CUBAN":
        raise ValueError("not a .cuban file")
    junk, bones, keys, flag, p, q, a, b = struct.unpack_from("<8I", data, 12)
    pos = [struct.unpack_from("<3f", data, 44 + 12 * i) for i in range(a)]
    quats = [struct.unpack_from("<4f", data, 44 + 12 * a + 16 * i) for i in range(b)]
    return {"bones": bones, "keys": keys, "flag": flag, "positions": pos, "quaternions": quats,
            "tables": data[44 + 12 * a + 16 * b:]}


def write_cuban(data, positions=None, quaternions=None):
    """The same file with the position and/or rotation palettes replaced (same number of each)."""
    info = read_cuban(data)
    out = bytearray(data)
    a, b = len(info["positions"]), len(info["quaternions"])
    if positions is not None:
        if len(positions) != a:
            raise ValueError("the number of positions cannot change")
        for i, v in enumerate(positions):
            struct.pack_into("<3f", out, 44 + 12 * i, *v)
    if quaternions is not None:
        if len(quaternions) != b:
            raise ValueError("the number of rotations cannot change")
        for i, v in enumerate(quaternions):
            struct.pack_into("<4f", out, 44 + 12 * a + 16 * i, *v)
    return bytes(out)
