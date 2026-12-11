"""The program's own mark, drawn here so no picture file is needed: a dusk sun behind dunes
with three leaning speed stripes, on a rounded dark tile. No game art.

    png(size) -> bytes     a PNG
    write_ico(path)        an .ico with several sizes
"""
import math
import struct
import zlib

SIZES = (16, 24, 32, 48, 64, 128, 256)


def _mix(a, b, t):
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))


def _sample(x, y):
    """Colour and cover (0..1) of the picture at x, y in 0..1."""
    # the rounded tile
    dx, dy = abs(x - 0.5) - 0.28, abs(y - 0.5) - 0.28
    if math.hypot(max(dx, 0), max(dy, 0)) + min(max(dx, dy), 0) > 0.22:
        return (0, 0, 0), 0.0
    colour = _mix((20, 18, 32), (74, 34, 40), y * y)             # dusk sky
    sun = math.hypot(x - 0.40, y - 0.60)
    if sun < 0.25:
        colour = _mix((255, 176, 103), (255, 122, 26), min(1.0, (y - 0.35) / 0.5))
    if y > 0.74 + 0.045 * math.sin(x * 7.0 + 0.6):               # far dune
        colour = (29, 18, 22)
    if y > 0.84 - 0.07 * math.sin(x * 3.2 + 2.0) * 0.8 - 0.02:   # near dune
        colour = (20, 14, 19)
    along = x + (y - 0.5) * 0.5                                  # leaning stripes
    for start, stripe in ((0.66, (255, 122, 26)), (0.77, (255, 176, 103)), (0.88, (255, 122, 26))):
        if start <= along < start + 0.075:
            colour = stripe
    return colour, 1.0


def png(size):
    rows = bytearray()
    sub = 3 if size <= 96 else 2             # samples a side, for smooth edges
    for py in range(size):
        rows.append(0)
        for px in range(size):
            r = g = b = a = 0.0
            for sy in range(sub):
                for sx in range(sub):
                    (cr, cg, cb), cover = _sample((px + (sx + 0.5) / sub) / size,
                                                  (py + (sy + 0.5) / sub) / size)
                    r += cr * cover
                    g += cg * cover
                    b += cb * cover
                    a += cover
            n = sub * sub
            if a:
                rows += bytes((int(r / a), int(g / a), int(b / a), int(255 * a / n)))
            else:
                rows += bytes((0, 0, 0, 0))

    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data
                + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF))

    return (b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(bytes(rows), 9)) + chunk(b"IEND", b""))


def write_ico(path, sizes=SIZES):
    images = [png(s) for s in sizes]
    head = struct.pack("<HHH", 0, 1, len(images))
    offset = 6 + 16 * len(images)
    table = b""
    for s, image in zip(sizes, images):
        table += struct.pack("<BBBBHHII", s % 256, s % 256, 0, 0, 1, 32, len(image), offset)
        offset += len(image)
    with open(path, "wb") as f:
        f.write(head + table + b"".join(images))
