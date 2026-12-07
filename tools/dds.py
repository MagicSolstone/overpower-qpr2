"""Turn saved game textures into pictures you can open, and back.

    py -3 tools\\dds.py sheet  <folder of .dds>  <out folder>
    py -3 tools\\dds.py png    <file.dds>        <out.png>
    py -3 tools\\dds.py dds    <picture.png>     <out.dds>

`sheet` writes contact sheets, biggest images first, with each image's number
under it. `dds` writes an uncompressed 32-bit DDS with its smaller copies,
which can be used as a replacement. Needs nothing beyond Python.
Reads DXT1/3/5 and uncompressed DDS, and 8-bit non-interlaced PNG.
"""
import struct
import sys
import zlib
from pathlib import Path


class Image:
    def __init__(self, width, height, pixels=None):
        self.width, self.height = width, height
        self.pixels = pixels if pixels is not None else bytearray(width * height * 4)  # RGBA

    def half(self):
        w, h = max(1, self.width // 2), max(1, self.height // 2)
        out = Image(w, h)
        for y in range(h):
            rows = (min(2 * y, self.height - 1), min(2 * y + 1, self.height - 1))
            for x in range(w):
                columns = (min(2 * x, self.width - 1), min(2 * x + 1, self.width - 1))
                at = [(r * self.width + c) * 4 for r in rows for c in columns]
                for k in range(4):
                    out.pixels[(y * w + x) * 4 + k] = sum(self.pixels[i + k] for i in at) // 4
        return out


def colour565(value):
    r, g, b = value >> 11, (value >> 5) & 63, value & 31
    return (r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2)


def blocks(data, width, height, kind):
    image = Image(width, height)
    offset = 0
    for top in range(0, height, 4):
        for left in range(0, width, 4):
            alphas = [255] * 16
            if kind == b"DXT3":
                bits = int.from_bytes(data[offset:offset + 8], "little")
                alphas = [((bits >> 4 * i) & 15) * 17 for i in range(16)]
                offset += 8
            elif kind == b"DXT5":
                a, b = data[offset], data[offset + 1]
                table = [a, b]
                steps = 7 if a > b else 5
                table += [((steps - i) * a + i * b) // steps for i in range(1, steps)]
                if steps == 5:
                    table += [0, 255]
                bits = int.from_bytes(data[offset + 2:offset + 8], "little")
                alphas = [table[(bits >> 3 * i) & 7] for i in range(16)]
                offset += 8
            c0, c1, bits = struct.unpack_from("<HHI", data, offset)
            offset += 8
            p, q = colour565(c0), colour565(c1)
            clear = kind == b"DXT1" and c0 <= c1
            if clear:
                third = tuple((x + y) // 2 for x, y in zip(p, q))
                colours = [p, q, third, (0, 0, 0)]
            else:
                colours = [p, q, tuple((2 * x + y) // 3 for x, y in zip(p, q)),
                           tuple((x + 2 * y) // 3 for x, y in zip(p, q))]
            for i in range(16):
                x, y = left + i % 4, top + i // 4
                if x < width and y < height:
                    index = (bits >> 2 * i) & 3
                    alpha = 0 if clear and index == 3 else alphas[i]
                    image.pixels[(y * width + x) * 4:(y * width + x) * 4 + 4] = \
                        bytes(colours[index]) + bytes([alpha])
    return image


def channel(value, mask, missing):
    if not mask:
        return missing
    shift = (mask & -mask).bit_length() - 1
    return ((value & mask) >> shift) * 255 // (mask >> shift)


def load_dds(data):
    height, width = struct.unpack_from("<II", data, 12)
    flags, fourcc, bits, red, green, blue, alpha = struct.unpack_from("<I4s5I", data, 80)
    body = data[128:]
    if flags & 4:
        if fourcc not in (b"DXT1", b"DXT3", b"DXT5"):
            raise ValueError(f"unsupported format {fourcc}")
        return blocks(body, width, height, fourcc)
    if bits not in (8, 16, 24, 32) or flags & 0x20:
        raise ValueError(f"unsupported {bits}-bit format, flags {flags:#x}")
    if flags & 0x20000 or flags & 2:  # brightness, or alpha only
        green = blue = red
    size = bits // 8
    image = Image(width, height)
    for i in range(width * height):
        value = int.from_bytes(body[i * size:(i + 1) * size], "little")
        image.pixels[i * 4:i * 4 + 4] = bytes((
            channel(value, red, 0), channel(value, green, 0), channel(value, blue, 0),
            channel(value, alpha if flags & 3 else 0, 255)))
    return image


def load_png(data):
    at, packed, palette, transparency = 8, b"", b"", b""
    while at < len(data):
        length, kind = struct.unpack_from(">I4s", data, at)
        chunk = data[at + 8:at + 8 + length]
        at += length + 12
        if kind == b"IHDR":
            width, height, depth, colour, _, _, interlace = struct.unpack(">IIBBBBB", chunk)
        elif kind == b"PLTE":
            palette = chunk
        elif kind == b"tRNS":
            transparency = chunk
        elif kind == b"IDAT":
            packed += chunk
    if depth != 8 or interlace:
        raise ValueError("only 8-bit non-interlaced PNG is supported")
    size = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[colour]
    raw = zlib.decompress(packed)
    stride = width * size
    previous = bytearray(stride)
    image = Image(width, height)
    for y in range(height):
        start = y * (stride + 1)
        method, line = raw[start], bytearray(raw[start + 1:start + 1 + stride])
        for i in range(stride):
            a = line[i - size] if i >= size else 0
            b, c = previous[i], previous[i - size] if i >= size else 0
            if method == 1:
                line[i] = (line[i] + a) & 255
            elif method == 2:
                line[i] = (line[i] + b) & 255
            elif method == 3:
                line[i] = (line[i] + (a + b) // 2) & 255
            elif method == 4:
                guess = a + b - c
                best = min((a, b, c), key=lambda v: abs(guess - v))
                line[i] = (line[i] + best) & 255
        previous = line
        for x in range(width):
            p = line[x * size:(x + 1) * size]
            if colour == 6:
                rgba = bytes(p)
            elif colour == 2:
                rgba = bytes(p) + b"\xff"
            elif colour == 3:
                i = p[0]
                rgba = palette[i * 3:i * 3 + 3] + bytes([transparency[i] if i < len(transparency) else 255])
            else:
                rgba = bytes((p[0], p[0], p[0], p[1] if colour == 4 else 255))
            image.pixels[(y * width + x) * 4:(y * width + x) * 4 + 4] = rgba
    return image


def load(path):
    data = Path(path).read_bytes()
    return load_dds(data) if data[:4] == b"DDS " else load_png(data)


def save_png(image, path):
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    stride = image.width * 4
    raw = b"".join(b"\0" + bytes(image.pixels[y * stride:(y + 1) * stride]) for y in range(image.height))
    Path(path).write_bytes(
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", image.width, image.height, 8, 6, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def save_dds(image, path):
    levels = [image]
    while max(levels[-1].width, levels[-1].height) > 1:
        levels.append(levels[-1].half())
    header = [124, 0x2100F, image.height, image.width, image.width * 4, 0, len(levels)]
    header += [0] * 11
    header += [32, 0x41, 0, 32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000]  # BGRA
    header += [0x401008, 0, 0, 0, 0]
    with open(path, "wb") as f:
        f.write(b"DDS " + struct.pack("<31I", *header))
        for level in levels:
            swapped = bytearray(level.pixels)
            swapped[0::4], swapped[2::4] = level.pixels[2::4], level.pixels[0::4]
            f.write(swapped)


# 3x5 digits for the labels, one number per character: 15 bits, top row first
FONT = dict(zip("0123456789ABCDEFx", (
    0x7B6F, 0x2C97, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249, 0x7BEF,
    0x7BCF, 0x2BED, 0x6BAE, 0x3923, 0x6B6E, 0x79A7, 0x79A4, 0x0AA8)))


def write_text(sheet, x, y, text):
    for letter in text:
        bits = FONT.get(letter, 0)
        for i in range(15):
            if bits >> (14 - i) & 1:
                for dx in range(2):
                    for dy in range(2):
                        at = ((y + i // 3 * 2 + dy) * sheet.width + x + i % 3 * 2 + dx) * 4
                        sheet.pixels[at:at + 4] = b"\xff\xff\xff\xff"
        x += 8


def sheets(source, out, columns=8, rows=6, cell=200):
    out.mkdir(parents=True, exist_ok=True)
    files, failed = [], []
    for path in sorted(source.glob("*.dds")):
        try:
            data = path.read_bytes()
            height, width = struct.unpack_from("<II", data, 12)
            files.append((width * height, path, load_dds(data)))
        except (ValueError, IndexError, struct.error) as error:
            failed.append(f"{path.name}: {error}")
    files.sort(key=lambda item: -item[0])
    per = columns * rows
    for number in range(0, len(files), per):
        sheet = Image(columns * cell, rows * (cell + 16))
        sheet.pixels[:] = bytes((40, 40, 40, 255)) * (sheet.width * sheet.height)
        for i, (_, path, image) in enumerate(files[number:number + per]):
            left, top = i % columns * cell, i // columns * (cell + 16)
            scale = max(image.width, image.height) / (cell - 4)
            scale = max(scale, 1.0)
            for y in range(int(image.height / scale)):
                for x in range(int(image.width / scale)):
                    at = (int(y * scale) * image.width + int(x * scale)) * 4
                    r, g, b, a = image.pixels[at:at + 4]
                    back = (255, 0, 255)  # shows through where see-through
                    to = ((top + 2 + y) * sheet.width + left + 2 + x) * 4
                    sheet.pixels[to:to + 3] = bytes((c * a + k * (255 - a)) // 255
                                                    for c, k in zip((r, g, b), back))
            write_text(sheet, left + 2, top + cell, path.stem[4:])
            write_text(sheet, left + 74, top + cell, f"{image.width}x{image.height}")
        save_png(sheet, out / f"sheet{number // per + 1}.png")
    print(f"{len(files)} images on {-(-len(files) // per)} sheets, {len(failed)} not readable")
    for line in failed[:10]:
        print(line)


if __name__ == "__main__":
    if len(sys.argv) != 4 or sys.argv[1] not in ("sheet", "png", "dds"):
        sys.exit(__doc__)
    command, first, second = sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3])
    if command == "sheet":
        sheets(first, second)
    elif command == "png":
        save_png(load(first), second)
    else:
        save_dds(load(first), second)
