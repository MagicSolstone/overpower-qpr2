"""Read a 3D model file (.obj, .glb, .gltf) as Blender writes it and turn it into a vehicle part mesh.

Blender's exporters default to Y up and -Z forward. The game has x to the right, y up, z forward
(a mirror of that), so z is negated and the face order reversed. Result of every reader:
(positions, normals, uvs, triangles) as plain lists, like vehicles.box_mesh.
"""
import base64
import json
import math
import struct

LIMIT = 29000          # the vehicle part files keep their counts in a range the editor can read back


def _normals(pos, tris):
    out = [[0.0, 0.0, 0.0] for _ in pos]
    for a, b, c in tris:
        u = [pos[b][i] - pos[a][i] for i in range(3)]
        v = [pos[c][i] - pos[a][i] for i in range(3)]
        n = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]
        for k in (a, b, c):
            for i in range(3):
                out[k][i] += n[i]
    for n in out:
        length = math.sqrt(sum(x * x for x in n)) or 1.0
        n[:] = [x / length for x in n]
    return [tuple(n) for n in out]


def read_obj(text, info=None, limit=LIMIT):
    """info: a list that gets one (object name, material) per triangle; .obj materials carry no colour here (None)."""
    name = ""
    points, coords, norms, verts, tris, seen = [], [], [], [], [], {}
    for line in text.splitlines():
        w = line.split()
        if not w:
            continue
        if w[0] in ("o", "g"):
            name = " ".join(w[1:])
        elif w[0] == "v" and len(w) >= 4:
            points.append((float(w[1]), float(w[2]), float(w[3])))
        elif w[0] == "vt" and len(w) >= 3:
            coords.append((float(w[1]), 1.0 - float(w[2])))
        elif w[0] == "vn" and len(w) >= 4:
            norms.append((float(w[1]), float(w[2]), float(w[3])))
        elif w[0] == "f" and len(w) >= 4:
            corner = []
            for word in w[1:]:
                n = (word.split("/") + ["", ""])[:3]
                key = tuple(int(x) if x else 0 for x in n)
                if key not in seen:
                    def pick(table, i):
                        return table[i - 1 if i > 0 else i] if i else None
                    seen[key] = len(verts)
                    verts.append((pick(points, key[0]), pick(coords, key[1]), pick(norms, key[2])))
                corner.append(seen[key])
            for i in range(1, len(corner) - 1):
                tris.append((corner[0], corner[i], corner[i + 1]))
                if info is not None:
                    info.append((name, None))
    if not tris:
        raise ValueError("the .obj has no faces")
    return _finish([v[0] for v in verts], [v[2] for v in verts], [v[1] for v in verts], tris, limit)


def _finish(pos, nor, uvs, tris, limit=LIMIT):
    if len(pos) > limit or len(tris) > limit:
        raise ValueError("too many triangles (up to %d vertices and %d triangles)" % (limit, limit))
    if all(n is None for n in nor):
        nor = _normals(pos, tris)
    nor = [n or (0.0, 1.0, 0.0) for n in nor]
    uvs = [u or (0.25, 0.5) for u in uvs]
    # to the game's axes: z negated, so the faces turn round
    pos = [(p[0], p[1], -p[2]) for p in pos]
    nor = [(n[0], n[1], -n[2]) for n in nor]
    tris = [(a, c, b) for a, b, c in tris]
    return pos, nor, uvs, tris


COMPONENT = {5120: ("b", 1), 5121: ("B", 1), 5122: ("h", 2), 5123: ("H", 2), 5125: ("I", 4), 5126: ("f", 4)}
WIDTH = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}


def _matrix(node):
    if "matrix" in node:
        return node["matrix"]
    t = node.get("translation", [0, 0, 0])
    x, y, z, w = node.get("rotation", [0, 0, 0, 1])
    s = node.get("scale", [1, 1, 1])
    r = [1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w),
         2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w),
         2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)]
    m = [0.0] * 16                                     # column-major, as glTF
    for c in range(3):
        for rr in range(3):
            m[c * 4 + rr] = r[c * 3 + rr] * s[c]
    m[12:15] = t
    m[15] = 1.0
    return m


def _mul(a, b):
    return [sum(a[k * 4 + r] * b[c * 4 + k] for k in range(4)) for c in range(4) for r in range(4)]


def read_gltf(doc, blob, info=None, limit=LIMIT):
    """info: a list that gets one (node name, material) per triangle; a material is None or
    {"colour": linear (r, g, b), "image": the picture file's bytes or None}."""
    def buffer(i):
        b = doc["buffers"][i]
        uri = b.get("uri")
        if uri is None:
            return blob
        if uri.startswith("data:"):
            return base64.b64decode(uri.split(",", 1)[1])
        raise ValueError("this .gltf points at a separate file: export a .glb (one file) instead")

    def access(index):
        a = doc["accessors"][index]
        fmt, size = COMPONENT[a["componentType"]]
        width = WIDTH[a["type"]]
        view = doc["bufferViews"][a["bufferView"]]
        data = buffer(view["buffer"])
        stride = view.get("byteStride") or size * width
        start = view.get("byteOffset", 0) + a.get("byteOffset", 0)
        rows = []
        for i in range(a["count"]):
            rows.append(struct.unpack_from("<%d%s" % (width, fmt), data, start + i * stride))
        return rows

    def material(index):
        if index is None:
            return None
        pbr = doc["materials"][index].get("pbrMetallicRoughness", {})
        image = None
        if "baseColorTexture" in pbr:
            source = doc["images"][doc["textures"][pbr["baseColorTexture"]["index"]]["source"]]
            if "bufferView" in source:
                view = doc["bufferViews"][source["bufferView"]]
                start = view.get("byteOffset", 0)
                image = bytes(buffer(view["buffer"])[start:start + view["byteLength"]])
            elif source.get("uri", "").startswith("data:"):
                image = base64.b64decode(source["uri"].split(",", 1)[1])
        return {"colour": tuple(pbr.get("baseColorFactor", [1, 1, 1, 1])[:3]), "image": image}

    pos, nor, uvs, tris = [], [], [], []

    def walk(index, parent):
        node = doc["nodes"][index]
        m = _mul(parent, _matrix(node))
        if "mesh" in node:
            for prim in doc["meshes"][node["mesh"]]["primitives"]:
                if prim.get("mode", 4) != 4:
                    continue
                att = prim["attributes"]
                p = access(att["POSITION"])
                base = len(pos)
                for q in p:
                    pos.append(tuple(m[0 * 4 + r] * q[0] + m[1 * 4 + r] * q[1] + m[2 * 4 + r] * q[2] + m[12 + r]
                                     for r in range(3)))
                if "NORMAL" in att:
                    for q in access(att["NORMAL"]):
                        n = tuple(m[0 * 4 + r] * q[0] + m[1 * 4 + r] * q[1] + m[2 * 4 + r] * q[2] for r in range(3))
                        length = math.sqrt(sum(x * x for x in n)) or 1.0
                        nor.append(tuple(x / length for x in n))
                else:
                    nor.extend([None] * len(p))
                if "TEXCOORD_0" in att:
                    uvs.extend(tuple(q) for q in access(att["TEXCOORD_0"]))
                else:
                    uvs.extend([None] * len(p))
                if "indices" in prim:
                    idx = [r[0] for r in access(prim["indices"])]
                else:
                    idx = list(range(len(p)))
                for i in range(0, len(idx) - 2, 3):
                    tris.append((base + idx[i], base + idx[i + 1], base + idx[i + 2]))
                    if info is not None:
                        info.append((node.get("name", ""), material(prim.get("material"))))
        for child in node.get("children", []):
            walk(child, m)

    identity = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]
    scene = doc["scenes"][doc.get("scene", 0)]
    for root in scene["nodes"]:
        walk(root, identity)
    if not tris:
        raise ValueError("no triangles found in the file")
    if any(n is None for n in nor):
        nor = [None] * len(pos)
    return _finish(pos, nor, uvs, tris, limit)


def read_glb(data, info=None, limit=LIMIT):
    if data[:4] != b"glTF":
        raise ValueError("not a .glb file")
    at, doc, blob = 12, None, b""
    while at + 8 <= len(data):
        length, kind = struct.unpack_from("<I4s", data, at)
        chunk = data[at + 8:at + 8 + length]
        if kind == b"JSON":
            doc = json.loads(chunk)
        elif kind == b"BIN\0":
            blob = chunk
        at += 8 + length
    if doc is None:
        raise ValueError("no model data in the .glb")
    return read_gltf(doc, blob, info, limit)


def read_any(name, data, info=None, limit=LIMIT):
    lower = name.lower()
    if lower.endswith(".obj"):
        return read_obj(data.decode("utf-8", "replace"), info, limit)
    if lower.endswith(".glb"):
        return read_glb(data, info, limit)
    if lower.endswith(".gltf"):
        return read_gltf(json.loads(data.decode("utf-8")), b"", info, limit)
    raise ValueError("use a .obj, .glb or .gltf file")


def transform(mesh, scale=1.0, offset=(0.0, 0.0, 0.0)):
    pos, nor, uvs, tris = mesh
    pos = [tuple(p[i] * scale + offset[i] for i in range(3)) for p in pos]
    return pos, nor, uvs, tris
