"""How far apart two pictures of the same size are, such as the Direct3D and the
Vulkan replay of one recording.

    py -3 tools/compare_pictures.py a.bmp b.bmp [difference.bmp]

Takes the 32-bit BMP files our renderers save. In the difference picture a pixel
is brighter the more it differs (times 16).
"""
import struct
import sys


def read(path):
    data = open(path, 'rb').read()
    offset, = struct.unpack_from('<I', data, 10)
    width, height = struct.unpack_from('<ii', data, 18)
    if struct.unpack_from('<H', data, 28)[0] != 32:
        sys.exit(path + ' is not a 32-bit BMP')
    return width, height, data[offset:]


def main():
    wa, ha, a = read(sys.argv[1])
    wb, hb, b = read(sys.argv[2])
    if (wa, ha) != (wb, hb):
        sys.exit('different sizes: %dx%d and %dx%d' % (wa, abs(ha), wb, abs(hb)))
    count = wa * abs(ha)
    out = bytearray(count * 4)
    differ = near = far = worst = 0
    for i in range(0, count * 4, 4):
        if a[i:i + 3] == b[i:i + 3]:
            continue
        d = max(abs(a[i] - b[i]), abs(a[i + 1] - b[i + 1]), abs(a[i + 2] - b[i + 2]))
        differ += 1
        near += d <= 2
        far += d > 16
        worst = max(worst, d)
        out[i:i + 3] = bytes((min(255, d * 16),)) * 3
    print('differ %.3f%% (within 2 of 255: %.3f%%, more than 16: %.4f%%), largest %d'
          % (100 * differ / count, 100 * near / count, 100 * far / count, worst))
    if len(sys.argv) > 3:
        with open(sys.argv[3], 'wb') as f:
            f.write(b'BM' + struct.pack('<IHHI', 54 + len(out), 0, 0, 54))
            f.write(struct.pack('<IiiHHIIiiII', 40, wa, ha, 1, 32, 0, len(out), 0, 0, 0, 0))
            f.write(out)


if __name__ == '__main__':
    main()
