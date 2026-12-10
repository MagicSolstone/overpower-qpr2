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
