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


# ---- poses per bone and key (the index tables, worked out from the game's loader at 0xF1C10) ------
def _padded(count, size=1):
    """Bytes of the first index table of `count` entries of `size` bytes: the game's loader goes on after a multiple of 4
    entries (not bytes). The second table is not padded."""
    return (count + -count % 4) * size


def read_pose(data):
    """positions[bone][key], quaternions[bone][key] of a .cuban file. Keys per bone are N, or N+1 when the
    flag is set. The index tables hold bone 0's N keys, then bone 1's, ...; with the flag set, one more entry per
    bone follows at the end (the extra key: in the lean animations it is the base riding pose)."""
    info = read_cuban(data)
    junk, bones, n, flag, pbits, qbits, a, b = struct.unpack_from("<8I", data, 12)
    keys = n + (1 if flag & 1 else 0)
    count = bones * keys
    table = info["tables"]
    out, at = [], 0
    for bits in (pbits, qbits):
        size = bits // 8
        fmt = {1: "B", 2: "H", 4: "I"}[size]
        out.append(struct.unpack_from("<%d%s" % (count, fmt), table, at))
        # the medal celebrations have 16-bit tables without the padding (the game itself reads those two entries off)
        padded = _padded(count, size)
        at += padded if len(table) >= padded + count * (qbits // 8) else count * size
    p_idx, q_idx = out
    slot = lambda bone, k: bone * n + k if k < n else bones * n + bone   # the extra key comes last, one per bone
    pos = [[info["positions"][p_idx[slot(bone, k)]] for k in range(keys)] for bone in range(bones)]
    quat = [[info["quaternions"][q_idx[slot(bone, k)]] for k in range(keys)] for bone in range(bones)]
    return {"bones": bones, "frames": n, "flag": flag, "keys": keys, "positions": pos, "quaternions": quat,
            "pbits": pbits, "qbits": qbits}


def build_cuban(pose):
    """A .cuban file from poses as read_pose returns them (palettes are rebuilt without repeats)."""
    bones, keys = pose["bones"], pose["keys"]
    def palette(values):
        table, index = [], {}
        out = []
        for row in values:
            for v in row:
                key = tuple(round(x, 7) for x in v)
                if key not in index:
                    index[key] = len(table)
                    table.append(tuple(v))
                out.append(index[key])
        return table, out
    n = pose["frames"]
    def ordered(rows):                                   # the extra key (if any) goes after all the others
        return [r[:n] for r in rows] + ([[r[n] for r in rows]] if keys > n else [])
    pos, p_idx = palette(ordered(pose["positions"]))
    quat, q_idx = palette(ordered(pose["quaternions"]))
    bits = lambda n: 8 if n <= 256 else 16 if n <= 65536 else 32
    pbits, qbits = bits(len(pos)), bits(len(quat))
    count = bones * keys
    head = b"CUBAN 1.02\0\0" + struct.pack("<8I", 0, bones, pose["frames"], pose["flag"], pbits, qbits, len(pos), len(quat))
    body = b"".join(struct.pack("<3f", *v) for v in pos) + b"".join(struct.pack("<4f", *v) for v in quat)
    out = bytearray(head + body)
    for n, (idx, bit) in enumerate(((p_idx, pbits), (q_idx, qbits))):
        fmt = {8: "B", 16: "H", 32: "I"}[bit]
        out += struct.pack("<%d%s" % (count, fmt), *idx)
        if n == 0:
            out += bytes(_padded(count, bit // 8) - count * (bit // 8))
    return bytes(out)
