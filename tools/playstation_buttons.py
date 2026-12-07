"""Make a replacement for the game's button picture with PlayStation symbols.

    py -3 tools\\playstation_buttons.py <saved tex_8B06FCBC.dds> <out folder>

Starts from your own saved copy of the picture, enlarges it, and redraws the
four coloured buttons by position: A becomes cross, B circle, X square and Y
triangle. The result contains game art, so keep it out of the repo.
"""
import colorsys
import sys
from pathlib import Path

import dds

SCALE = 2
# the Xbox button colour (hue, 0..1) tells which button each disc is
SYMBOLS = ((0.58, "square", (255, 130, 200)),    # X, blue
           (0.40, "cross", (125, 170, 255)),     # A, green
           (0.97, "circle", (255, 95, 95)),      # B, red
           (0.12, "triangle", (80, 225, 180)))   # Y, yellow


def enlarge(image, scale):
    out = dds.Image(image.width * scale, image.height * scale)
    for y in range(out.height):
        fy = min(max((y + 0.5) / scale - 0.5, 0), image.height - 1)
        y0 = int(fy)
        y1 = min(y0 + 1, image.height - 1)
        for x in range(out.width):
            fx = min(max((x + 0.5) / scale - 0.5, 0), image.width - 1)
            x0 = int(fx)
            x1 = min(x0 + 1, image.width - 1)
            for k in range(4):
                top = image.pixels[(y0 * image.width + x0) * 4 + k] * (1 - fx + x0) \
                    + image.pixels[(y0 * image.width + x1) * 4 + k] * (fx - x0)
                low = image.pixels[(y1 * image.width + x0) * 4 + k] * (1 - fx + x0) \
                    + image.pixels[(y1 * image.width + x1) * 4 + k] * (fx - x0)
                out.pixels[(y * out.width + x) * 4 + k] = int(top * (1 - fy + y0) + low * (fy - y0) + 0.5)
    return out


def shapes(image):
    """Bounding box and colour of each separate opaque shape."""
    seen = bytearray(image.width * image.height)
    for start in range(image.width * image.height):
        if seen[start] or image.pixels[start * 4 + 3] < 128:
            continue
        seen[start] = 1
        todo, found = [start], []
        while todo:
            at = todo.pop()
            found.append(at)
            x, y = at % image.width, at // image.width
            for nx, ny in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)):
                n = ny * image.width + nx
                if 0 <= nx < image.width and 0 <= ny < image.height \
                        and not seen[n] and image.pixels[n * 4 + 3] >= 128:
                    seen[n] = 1
                    todo.append(n)
        xs = [i % image.width for i in found]
        ys = [i // image.width for i in found]
        coloured = []
        for i in found:
            h, s, v = colorsys.rgb_to_hsv(*(c / 255 for c in image.pixels[i * 4:i * 4 + 3]))
            if s > 0.6 and v > 0.4:
                coloured.append(h)
        hue = sorted(coloured)[len(coloured) // 2] if len(coloured) > len(found) // 4 else None
        yield min(xs), min(ys), max(xs) + 1, max(ys) + 1, hue


def distance(x, y, ax, ay, bx, by):
    """Distance from a point to the line segment a-b."""
    dx, dy = bx - ax, by - ay
    t = max(0.0, min(1.0, ((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy)))
    return ((x - ax - t * dx) ** 2 + (y - ay - t * dy) ** 2) ** 0.5


def symbol_distance(name, x, y):
    """Distance from a point to the symbol's line, in button radii."""
    if name == "circle":
        return abs((x * x + y * y) ** 0.5 - 0.48)
    if name == "cross":
        return min(distance(x, y, -0.42, -0.42, 0.42, 0.42),
                   distance(x, y, -0.42, 0.42, 0.42, -0.42))
    if name == "square":
        corners = ((-0.42, -0.42), (0.42, -0.42), (0.42, 0.42), (-0.42, 0.42))
    else:
        corners = ((0.0, -0.55), (0.50, 0.32), (-0.50, 0.32))
    return min(distance(x, y, *corners[i - 1], *corners[i]) for i in range(len(corners)))


def button(image, box, name, colour):
    left, top, right, bottom = box
    cx, cy = (left + right) / 2, (top + bottom) / 2
    radius = max(right - left, bottom - top) / 2
    pixel = 1 / radius
    for y in range(top - 1, bottom + 1):
        for x in range(left - 1, right + 1):
            if not (0 <= x < image.width and 0 <= y < image.height):
                continue
            u, v = (x + 0.5 - cx) / radius, (y + 0.5 - cy) / radius
            r = (u * u + v * v) ** 0.5
            cover = max(0.0, min(1.0, (1 - r) / pixel + 0.5))       # smooth disc edge
            face = 62 - 30 * max(0.0, v) - 18 * r if r < 0.86 else 150 - 70 * v
            line = max(0.0, min(1.0, (0.09 - symbol_distance(name, u, v)) / pixel + 0.5))
            at = (y * image.width + x) * 4
            for k in range(3):
                image.pixels[at + k] = int(face * (1 - line) + colour[k] * line)
            image.pixels[at + 3] = int(255 * cover)


def main(source, out):
    image = dds.load(source)
    big = enlarge(image, SCALE)
    done = []
    for left, top, right, bottom, hue in shapes(image):
        if hue is None or not 24 <= right - left <= 44:
            continue
        _, name, colour = min(SYMBOLS, key=lambda s: min(abs(s[0] - hue), 1 - abs(s[0] - hue)))
        button(big, tuple(SCALE * v for v in (left, top, right, bottom)), name, colour)
        done.append(name)
    out.mkdir(parents=True, exist_ok=True)
    dds.save_dds(big, out / Path(source).name)
    dds.save_png(big, out / (Path(source).stem + ".preview.png"))
    print(f"redrew {len(done)} buttons: {' '.join(done)}")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(Path(sys.argv[1]), Path(sys.argv[2]))
