"""Ground of your own: a height map with painted textures, built into the game.

What the game gets:
- the visible ground as 64 models (`mod_tr_XY`) placed like any other object,
- the drivable surface as a new collision file (`.kdt`), replacing the old one,
- the track's original world mesh emptied (every triangle collapsed), and put
  back if the terrain is removed.

The description is kept next to the track as `terrain.json`:
  size      metres along each side (256, 512 or 1024); always 128 x 128 cells
  x, z      the corner with the lowest x and z
  heights   129 x 129 numbers, rows running along x, one row per z
  paint     128 x 128 texture numbers, same order
  textures  [{"game": "Env/name"} | {"colour": "#rrggbb"} | {"image": ...}]
  blocky    flat-topped blocks with upright sides
  mountains {"colour": "#rrggbb", "height": metres} or null
"""
import base64
import math
import struct

import models
import track_data
import water

CELLS = 128                 # a side; 8 x 8 tiles of 16, and leaves of 2 x 2
TILE = 16
SIZES = (256, 512, 1024)
PREFIX = "mod_tr_"
NODES = 5461                # a four-way tree six levels deep, as the disc uses
WALL_TYPE = 25              # surface type of steep rock on the disc's tracks
GROUND_TYPE = 10            # and of ordinary ground (sand)


def check(spec):
    """The description with everything present and in range."""
    size = int(spec["size"])
    if size not in SIZES:
        raise ValueError(f"terrain size must be one of {SIZES}")
    heights = [max(-500.0, min(1000.0, float(v))) for v in spec["heights"]]
    paint = [int(v) for v in spec["paint"]]
    textures = list(spec["textures"])
    if len(heights) != (CELLS + 1) ** 2 or len(paint) != CELLS ** 2:
        raise ValueError("terrain grid has the wrong size")
    if not 1 <= len(textures) <= 12 or any(not 0 <= p < len(textures) for p in paint):
        raise ValueError("terrain needs 1 to 12 textures")
    mountains = spec.get("mountains") or None
    if mountains:
        mountains = {"colour": str(mountains.get("colour", "#6a6f80")),
                     "height": max(5.0, min(400.0, float(mountains.get("height", 90))))}
    return {"size": size, "x": float(spec["x"]), "z": float(spec["z"]), "heights": heights,
            "paint": paint, "textures": textures, "blocky": bool(spec.get("blocky")),
            "blend": bool(spec.get("blend")),
            "mountains": mountains}


# --- the surface as triangles --------------------------------------------------

def cell_faces(spec, i, k):
    """The polygons of cell (i along x, k along z): [(points, is_wall)]."""
    step = spec["size"] / CELLS
    h, row = spec["heights"], CELLS + 1
    x0, z0 = spec["x"] + i * step, spec["z"] + k * step
    x1, z1 = x0 + step, z0 + step
    if not spec["blocky"]:
        a, b = h[k * row + i], h[k * row + i + 1]
        c, d = h[(k + 1) * row + i], h[(k + 1) * row + i + 1]
        p00, p10, p01, p11 = [x0, a, z0], [x1, b, z0], [x0, c, z1], [x1, d, z1]
        return [([p00, p01, p11], False), ([p00, p11, p10], False)]

    def level(i, k):                # a block's height, in steps of half a cell
        total = h[k * row + i] + h[k * row + i + 1] + h[(k + 1) * row + i] + h[(k + 1) * row + i + 1]
        return round(total / 4 / (step / 2)) * (step / 2)

    top = level(i, k)
    faces = [([[x0, top, z0], [x0, top, z1], [x1, top, z1]], False),
             ([[x0, top, z0], [x1, top, z1], [x1, top, z0]], False)]
    # sides down to lower neighbours, each facing that neighbour
    for di, dk, p, q, out in ((-1, 0, (x0, z0), (x0, z1), (-1, 0, 0)), (1, 0, (x1, z0), (x1, z1), (1, 0, 0)),
                              (0, -1, (x0, z0), (x1, z0), (0, 0, -1)), (0, 1, (x0, z1), (x1, z1), (0, 0, 1))):
        if not (0 <= i + di < CELLS and 0 <= k + dk < CELLS):
            continue
        low = level(i + di, k + dk)
        if low >= top - 1e-6:
            continue
        quad = [[p[0], low, p[1]], [q[0], low, q[1]], [q[0], top, q[1]], [p[0], top, p[1]]]
        quad = models._face(quad, out)
        faces += [([quad[0], quad[1], quad[2]], True), ([quad[0], quad[2], quad[3]], True)]
    return faces


def vertex_normals(spec):
    step, row = spec["size"] / CELLS, CELLS + 1
    h, out = spec["heights"], []
    for k in range(row):
        for i in range(row):
            dx = (h[k * row + min(i + 1, CELLS)] - h[k * row + max(i - 1, 0)]) / (2 * step)
            dz = (h[min(k + 1, CELLS) * row + i] - h[max(k - 1, 0) * row + i]) / (2 * step)
            length = math.sqrt(dx * dx + 1 + dz * dz)
            out.append((-dx / length, 1 / length, -dz / length))
    return out


# --- what you see ----------------------------------------------------------------

# How the ground drives, by the number the game's collision uses (the order of
# Setup/Materials.xml, counting from 0: None is 0, Invisible 1, Tarmac 2 ... Checked
# against the disc's own tracks: Glacier is mostly 16 (snow), 17 (loose snow), 19 (ice)
# and 23 (metal walls); Dunes 10 (sand), 11 (loose sand), 20 (water), 24 (wood) and
# 25 (steep rock, no friction); Swamp 13 (mud), 9 (grass) and 21 (boardwalk wood).
# Loose snow, snow banks, wet tarmac and water throw up water spray; plain snow and
# ice do not.
SURFACES = {"Tarmac": 2, "Dirt": 5, "Loose dirt": 6, "Gravel": 8, "Grass": 9, "Sand": 10,
            "Loose sand": 11, "Sand bank": 12, "Mud": 13, "Loose mud": 14, "Snow": 16,
            "Loose snow": 17, "Ice": 19, "Water": 20, "Wood": 21}


def texture_files(spec, disc):
    """[(name, .bog bytes, game surface type)] for the painted textures."""
    out = []
    for number, choice in enumerate(spec["textures"]):
        if "game" in choice:
            env, name = choice["game"].split("/", 1)
            path = disc / "Levels" / env / "Textures" / (name + ".bog")
            if path.parent.parent.parent != disc / "Levels" or not path.is_file():
                raise ValueError(f"no texture {choice['game']}")
            out.append((name, path.read_bytes(), chosen_surface(choice) or surface_type(disc, env, name)))
            continue
        if "image" in choice:
            bog = models.write_bog(base64.b64decode(choice["image"]), int(choice["width"]), int(choice["height"]))
        else:
            colour = str(choice.get("colour", "#8a7a50")).lstrip("#")
            bog = models.flat_texture([int(colour[i:i + 2], 16) for i in (0, 2, 4)])
        out.append((f"mod_gr_{number:02d}", bog, chosen_surface(choice) or GROUND_TYPE))
    return out


def chosen_surface(choice):
    """The surface the author picked for a texture, or None to go by the disc."""
    return SURFACES.get(choice.get("surface"))


_types = {}


def surface_type(disc, env, texture):
    """What kind of ground (sand, grass, ...) the disc's tracks use this texture
    for: the collision type most often found under it."""
    if env not in _types:
        found = {}
        row_path = disc / "Levels" / (env + "1") / "World" / (env + "1.row")
        kdt_path = disc / "Levels" / (env + "1") / "Kdt" / (env + "1.kdt")
        if row_path.is_file() and kdt_path.is_file():
            row, kdt = row_path.read_bytes(), kdt_path.read_bytes()

            def key(points):
                return tuple(sorted((round(p[0] * 2), round(p[2] * 2)) for p in points))

            under = {}
            for i in range(struct.unpack_from("<I", kdt, 0)[0]):
                corners = track_data.corners_of(kdt, i)
                if corners and all(abs(v) < 1e6 for p in corners for v in p):
                    under[key(corners)] = struct.unpack_from("<I", kdt, 4 + 92 * i + 88)[0]
            names = track_data.materials(row)
            for chunk in track_data.chunks(row):
                if chunk["material"] >= len(names):
                    continue
                counts = found.setdefault(names[chunk["material"]].lower(), {})
                indices = chunk["indices"]
                for t in range(0, len(indices), 3):
                    points = [track_data.point(row, chunk["points"][j]) for j in indices[t:t + 3]]
                    kind = under.get(key(points))
                    if kind is not None:
                        counts[kind] = counts.get(kind, 0) + 1
        _types[env] = {name: max(c, key=c.get) for name, c in found.items() if c}
    kind = _types[env].get(texture.lower(), GROUND_TYPE)
    # a texture the disc uses mostly under ponds would turn all your ground into water (spray, a
    # mirror sheet over everything); water has to be chosen on purpose
    return GROUND_TYPE if kind in (20, 26, 27) else kind


BAKE = 512                  # pixels along a blended tile's picture


def tiles(spec, template, textures, bakes=None, extra=None):
    """[(model name, (x, z) where it stands, .rom bytes)]

    bakes: {(tx, ty): rgb bytes} pictures for tiles where textures blend; each such tile
    then has one texture, mapped once over the whole tile. Their .bog files are appended to extra."""
    bakes = bakes or {}
    step, normals, row = spec["size"] / CELLS, vertex_normals(spec), CELLS + 1
    repeat = 8.0                        # metres per copy of a texture
    out = []
    for ty in range(CELLS // TILE):
        for tx in range(CELLS // TILE):
            cx = spec["x"] + (tx + 0.5) * TILE * step
            cz = spec["z"] + (ty + 0.5) * TILE * step
            baked = bakes.get((tx, ty))
            groups = {}
            for k in range(ty * TILE, (ty + 1) * TILE):
                for i in range(tx * TILE, (tx + 1) * TILE):
                    for points, wall in cell_faces(spec, i, k):
                        flat = models.normal(*points)
                        verts = groups.setdefault(0 if baked else spec["paint"][k * CELLS + i], [])
                        for p in points:
                            if spec["blocky"]:
                                n = flat
                            else:
                                gi = int(round((p[0] - spec["x"]) / step))
                                gk = int(round((p[2] - spec["z"]) / step))
                                n = normals[gk * row + gi]
                            if baked:
                                span = TILE * step
                                m = span / (BAKE - 2)          # the picture has a spare pixel round the tile
                                uv = ((p[0] - cx + span / 2 + m) / (span + 2 * m),
                                      (cz + span / 2 + m - p[2]) / (span + 2 * m))
                            elif wall:
                                uv = ((p[0] + p[2]) / repeat, -p[1] / repeat)
                            else:
                                uv = (p[0] / repeat, -p[2] / repeat)
                            verts.append(([p[0] - cx, p[1], p[2] - cz], list(n), uv, models.shade(n)))
            used = sorted(groups)
            if baked:
                name = f"mod_bk_{tx}{ty}"
                extra.append((name, models.write_bog(baked, BAKE, BAKE), GROUND_TYPE))
                rom = models.write_rom(template, [name], [(0, groups[0])])
            else:
                rom = models.write_rom(template, [textures[t][0] for t in used],
                                       [(number, groups[t]) for number, t in enumerate(used)])
            out.append((f"{PREFIX}{tx}{ty}", (cx, cz), rom))
    return out


def mountains(spec, template):
    """A jagged ring far outside the map, seen from inside: (name, (x, z), rom,
    (texture name, bytes)) or None."""
    wanted = spec["mountains"]
    if not wanted:
        return None
    size = spec["size"]
    cx, cz = spec["x"] + size / 2, spec["z"] + size / 2
    base = min(spec["heights"]) - 10
    radius, sides = size * 0.78, 48
    colour = wanted["colour"].lstrip("#")
    bog = models.flat_texture([int(colour[i:i + 2], 16) for i in (0, 2, 4)], grain=14)

    def peak(i):                        # the same silhouette every time
        i %= sides
        return base + wanted["height"] * (0.55 + 0.45 * abs(math.sin(i * 2.17) * math.cos(i * 0.83)))

    verts = []
    for i in range(sides):
        a, b = 2 * math.pi * i / sides, 2 * math.pi * (i + 1) / sides
        pa, pb = (radius * math.cos(a), radius * math.sin(a)), (radius * math.cos(b), radius * math.sin(b))
        quad = [[pa[0], base, pa[1]], [pb[0], base, pb[1]], [pb[0], peak(i + 1), pb[1]], [pa[0], peak(i), pa[1]]]
        inward = [-math.cos((a + b) / 2), 0, -math.sin((a + b) / 2)]
        quad = models._face(quad, inward)
        for points in ([quad[0], quad[1], quad[2]], [quad[0], quad[2], quad[3]]):
            n = models.normal(*points)
            light = int(70 + 30 * abs(math.sin(i * 1.3)))
            for p in points:
                verts.append((p, n, (p[0] / 60, -p[1] / 60), bytes((light, light, light, 255))))
    rom = models.write_rom(template, ["mod_gr_far"], [(0, verts)])
    return PREFIX + "far", (cx, cz), rom, ("mod_gr_far", bog)


# --- what you drive on -------------------------------------------------------------

def _triangle(points, kind):
    """One 92-byte collision record. The corners are given facing the front (as
    for a model); the record wants the other way round."""
    a, b, c = points[0], points[2], points[1]
    n = models.normal(points[0], points[1], points[2])
    corners = (a, b, c)
    record = struct.pack("<4f", *n, -sum(n[i] * a[i] for i in range(3)))
    # edges between corners 0-1, 0-2 and 1-2, each facing away from the third
    for first, second, third in ((0, 1, 2), (0, 2, 1), (1, 2, 0)):
        p, q, r = corners[first], corners[second], corners[third]
        along = [q[i] - p[i] for i in range(3)]
        out = models._cross(along, n)
        length = math.sqrt(sum(v * v for v in out)) or 1.0
        out = [v / length for v in out]
        if sum(out[i] * (r[i] - p[i]) for i in range(3)) > 0:
            out = [-v for v in out]
        record += struct.pack("<4f", *out, -sum(out[i] * p[i] for i in range(3)))
    low = [min(p[i] for p in points) for i in range(3)]
    high = [max(p[i] for p in points) for i in range(3)]
    return record + struct.pack("<6fI", *low, *high, kind), low, high


def collision(spec, textures, wet=()):
    """A whole .kdt: the ground, and walls around the edge. wet: the map's water (water.sheets), under which it
    drives as water."""
    leaves = [[] for _ in range(64 * 64)]
    step = spec["size"] / CELLS
    for k in range(CELLS):
        for i in range(CELLS):
            kind = textures[spec["paint"][k * CELLS + i]][2]
            leaf = leaves[(k // 2) * 64 + i // 2]
            faces = cell_faces(spec, i, k)
            for points, wall in faces:
                under = wet and water.covers(wet, *(sum(p[a] for p in points) / 3 for a in range(3)))
                leaf.append(_triangle(points, water.SURFACE if under else WALL_TYPE if wall else kind))
            # a high wall along the outside, facing in, so nobody falls off
            top = max(spec["heights"]) + 60
            x0, z0 = spec["x"] + i * step, spec["z"] + k * step
            for at_edge, p, q, inward in (
                    (i == 0, (x0, z0), (x0, z0 + step), (1, 0, 0)),
                    (i == CELLS - 1, (x0 + step, z0), (x0 + step, z0 + step), (-1, 0, 0)),
                    (k == 0, (x0, z0), (x0 + step, z0), (0, 0, 1)),
                    (k == CELLS - 1, (x0, z0 + step), (x0 + step, z0 + step), (0, 0, -1))):
                if at_edge:
                    low = min(spec["heights"]) - 20
                    quad = models._face([[p[0], low, p[1]], [q[0], low, q[1]], [q[0], top, q[1]],
                                         [p[0], top, p[1]]], inward)
                    leaf.append(_triangle([quad[0], quad[1], quad[2]], WALL_TYPE))
                    leaf.append(_triangle([quad[0], quad[2], quad[3]], WALL_TYPE))

    return tree(leaves)


def tree(leaves):
    """A .kdt from the triangles of its 64 x 64 leaves, rows running along x."""
    records, nodes = [], []

    def build(x, z, width):             # x, z, width in leaves
        number = len(nodes)
        nodes.append(None)
        if width == 1:
            inside = leaves[z * 64 + x]
            first = len(records)
            records.extend(r for r, _, _ in inside)
            low = [min(t[1][i] for t in inside) for i in range(3)]
            high = [max(t[2][i] for t in inside) for i in range(3)]
            nodes[number] = (-1, -1, -1, -1, len(inside), first, low, high)
        else:
            half = width // 2
            children = [build(x + dx * half, z + dz * half, half) for dz in (0, 1) for dx in (0, 1)]
            low = [min(nodes[c][6][i] for c in children) for i in range(3)]
            high = [max(nodes[c][7][i] for c in children) for i in range(3)]
            nodes[number] = (*children, 0, -1, low, high)
        return number

    build(0, 0, 64)
    assert len(nodes) == NODES
    out = bytearray(struct.pack("<I", len(records)))
    out += b"".join(records)
    out += struct.pack("<I", len(nodes))
    for node in nodes:
        out += struct.pack("<6i6f", *node[:6], *node[6], *node[7])
    return bytes(out)


# --- the world file --------------------------------------------------------------

def empty_world(row):
    """Collapse every triangle and patch of the original world mesh (a bytearray)."""
    chunks, patches = track_data.chunks(bytes(row)), track_data.patches(bytes(row))
    for chunk in chunks:
        row[chunk["at"] + 44:chunk["at"] + 44 + 4 * len(chunk["indices"])] = bytes(4 * len(chunk["indices"]))
    gone = struct.pack("<48f", *([0.0] * 16 + [-5000.0] * 16 + [0.0] * 16))
    for patch in patches:       # all control points in one place, out of sight
        row[patch["at"] + 12:patch["at"] + 204] = gone


def restore_world(row, disc_row):
    """Put the original triangles and patches back. Records added or removed
    ahead of the mesh have moved all of it by the difference in length."""
    shift = len(row) - len(disc_row)
    spans = [(c["at"] + 44, 4 * len(c["indices"])) for c in track_data.chunks(disc_row)]
    spans += [(p["at"] + 12, 192) for p in track_data.patches(disc_row)]
    for start, length in spans:
        row[start + shift:start + shift + length] = disc_row[start:start + length]


SUNK = 10000.0


def sink_zones(row, away):
    """The original track's water and weather volumes would lie across new
    ground (a start line under water throws every rider into the sea). Sink
    them far below it; away=False brings them back."""
    for box in track_data.boxes(bytes(row)):
        if track_data.kind(box["name"]) != "other" or (box["position"][1] > -SUNK / 2) != away:
            continue
        box["position"][1] += -SUNK if away else SUNK
        track_data.write_box(row, box)


def height_at(spec, x, z):
    step, row = spec["size"] / CELLS, CELLS + 1
    gx = max(0.0, min(CELLS - 1e-6, (x - spec["x"]) / step))
    gz = max(0.0, min(CELLS - 1e-6, (z - spec["z"]) / step))
    i, k = int(gx), int(gz)
    fx, fz = gx - i, gz - k
    h = spec["heights"]
    a, b, c, d = h[k * row + i], h[k * row + i + 1], h[(k + 1) * row + i], h[(k + 1) * row + i + 1]
    # the two triangles of a cell meet along the diagonal from (0,0) to (1,1)
    if fz >= fx:
        return a + (d - c) * fx + (c - a) * fz
    return a + (b - a) * fx + (d - b) * fz
