"""Compares a replayed frame with a screenshot of the game.

    py -3 tools/compare_frames.py game.bmp replay.bmp difference.bmp

The replay is averaged down to the screenshot's size. A folder may be given
instead of one screenshot: the closest picture in it is used. Prints how far
apart the two are and writes a picture in which brighter means more different.
"""
import glob
import os
import struct
import sys


def read_bmp(path):
    data = open(path, 'rb').read()
    offset, = struct.unpack_from('<I', data, 10)
    width, height = struct.unpack_from('<ii', data, 18)
    bits, = struct.unpack_from('<H', data, 28)
    step = bits // 8
    stride = (width * step + 3) & ~3
    rows = [data[offset + y * stride:offset + y * stride + width * step]
            for y in range(abs(height))]
    if height > 0:                      # stored bottom row first
        rows.reverse()
    return width, abs(height), step, rows


def closest(folder, ours, rs, rw):
    """The picture in the folder most like ours, judged on a grid of pixels."""
    best = None
    for path in sorted(glob.glob(os.path.join(folder, '*.bmp'))):
        gw, gh, gs, game = read_bmp(path)
        k = rw // gw
        score = sum(abs(ours[y * k][x * k * rs + c] - game[y][x * gs + c])
                    for y in range(0, gh, 8) for x in range(0, gw, 8) for c in range(3))
        if best is None or score < best[0]:
            best = score, path
    if best is None:
        sys.exit('no pictures in ' + folder)
    return best[1]


def main():
    rw, rh, rs, ours = read_bmp(sys.argv[2])
    path = sys.argv[1]
    if os.path.isdir(path):
        path = closest(path, ours, rs, rw)
        print('closest picture:', os.path.basename(path))
    gw, gh, gs, game = read_bmp(path)
    scale = rw // gw
    total, far, signed = 0, 0, [0, 0, 0]
    out = []
    for y in range(gh):
        row = bytearray()
        for x in range(gw):
            worst = 0
            for c in range(3):          # blue, green, red
                s = 0
                for j in range(scale):
                    line = ours[y * scale + j]
                    for i in range(scale):
                        s += line[(x * scale + i) * rs + c]
                d = s // (scale * scale) - game[y][x * gs + c]
                signed[c] += d
                total += abs(d)
                worst = max(worst, abs(d))
            far += worst > 24
            v = min(255, worst * 4)
            row += bytes((v, v, v))
        out.append(bytes(row) + bytes((-len(row)) % 4))
    n = gw * gh
    print('average difference per colour: %.1f of 255' % (total / (n * 3)))
    print('pixels more than 24 apart: %.1f%%' % (100 * far / n))
    print('ours minus game, average: red %+.1f, green %+.1f, blue %+.1f'
          % (signed[2] / n, signed[1] / n, signed[0] / n))
    body = b''.join(reversed(out))
    with open(sys.argv[3], 'wb') as f:
        f.write(b'BM' + struct.pack('<IHHI', 54 + len(body), 0, 0, 54))
        f.write(struct.pack('<IiiHHIIiiII', 40, gw, gh, 1, 24, 0, len(body), 0, 0, 0, 0))
        f.write(body)


if __name__ == '__main__':
    main()
