"""The game's sound banks (Sound\\<bank>\\SampleBank.xwb) and its Xbox ADPCM (docs/sound.md, "The banks").

A bank is "WBND", version 1, flags, the number of sounds, a 64-byte name, then 20 bytes a sound (format, offset,
length, loop start, loop length) and the sound data. The game reads the whole file and sizes its memory from it,
so a sound may be any length.
"""
import struct

HEADER, ENTRY = 80, 20
BLOCK, SAMPLES = 36, 64                  # bytes and samples of one channel's ADPCM block

STEPS = (7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88,
         97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
         724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660,
         4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818,
         18500, 20350, 22385, 24623, 27086, 29794, 32767)
MOVES = (-1, -1, -1, -1, 2, 4, 6, 8)


def step_nibble(value, index, nibble):
    """The decoder's step: the next sample and step index."""
    step = STEPS[index]
    delta = step >> 3
    if nibble & 4:
        delta += step
    if nibble & 2:
        delta += step >> 1
    if nibble & 1:
        delta += step >> 2
    value = max(-32768, value - delta) if nibble & 8 else min(32767, value + delta)
    return value, max(0, min(88, index + MOVES[nibble & 7]))


def decode(data, channels, blocks=None):
    """ADPCM blocks to interleaved 16-bit samples (a list)."""
    block = BLOCK * channels
    whole = len(data) // block
    blocks = whole if blocks is None else min(blocks, whole)
    out = [0] * (blocks * SAMPLES * channels)
    for b in range(blocks):
        start = b * block
        for c in range(channels):
            value, index = struct.unpack_from("<hB", data, start + 4 * c)
            index = min(index, 88)
            to = b * SAMPLES * channels + c
            for group in range(8):                  # 4 bytes of one channel, then 4 of the next
                word = start + 4 * channels + (group * channels + c) * 4
                for byte in data[word:word + 4]:
                    for nibble in (byte & 15, byte >> 4):
                        value, index = step_nibble(value, index, nibble)
                        out[to] = value
                        to += channels
    return out


def encode(samples):
    """Mono 16-bit samples to ADPCM blocks; the last block is filled out with silence."""
    samples = list(samples) + [0] * (-len(samples) % SAMPLES)
    out = bytearray()
    index = 0
    for start in range(0, len(samples), SAMPLES):
        value = samples[start]                      # the block's header holds where it starts from
        out += struct.pack("<hBB", value, index, 0)
        nibbles = []
        for wanted in samples[start:start + SAMPLES]:
            diff = wanted - value
            nibble = 8 if diff < 0 else 0
            nibble |= min(7, (abs(diff) << 2) // STEPS[index])
            value, index = step_nibble(value, index, nibble)
            nibbles.append(nibble)
        out += bytes(nibbles[i] | nibbles[i + 1] << 4 for i in range(0, SAMPLES, 2))
    return bytes(out)


def wav(samples, channels, rate):
    """A plain 16-bit WAV, which a browser can play."""
    pcm = struct.pack("<%dh" % len(samples), *samples)
    return (b"RIFF" + struct.pack("<I", 36 + len(pcm)) + b"WAVEfmt " +
            struct.pack("<IHHIIHH", 16, 1, channels, rate, rate * channels * 2, channels * 2, 16) +
            b"data" + struct.pack("<I", len(pcm)) + pcm)


def mini_format(word):
    """(adpcm, channels, rate) of a sound's format word."""
    return bool(word & 1), (word >> 1) & 7, (word >> 4) & 0x3FFFFFF


def read(data):
    """(the 80 header bytes, [{format, data, loop}])."""
    if data[:4] != b"WBND" or struct.unpack_from("<I", data, 4)[0] != 1:
        raise ValueError("not one of the game's sound banks")
    count = struct.unpack_from("<I", data, 12)[0]
    base = HEADER + ENTRY * count
    sounds = []
    for i in range(count):
        fmt, offset, length, loop, loop_length = struct.unpack_from("<5I", data, HEADER + ENTRY * i)
        if base + offset + length > len(data):
            raise ValueError("this sound bank is cut short")
        sounds.append({"format": fmt, "data": data[base + offset:base + offset + length], "loop": (loop, loop_length)})
    return data[:HEADER], sounds


def build(header, sounds):
    table, body = bytearray(), bytearray()
    for s in sounds:
        table += struct.pack("<5I", s["format"], len(body), len(s["data"]), *s["loop"])
        body += s["data"]
    return header + bytes(table) + bytes(body)


def seconds(sound):
    adpcm, channels, rate = mini_format(sound["format"])
    size = len(sound["data"])
    frames = size // (BLOCK * channels) * SAMPLES if adpcm else size // (2 * channels)
    return frames / rate


def samples_of(sound):
    """(samples, channels, rate) of one sound."""
    adpcm, channels, rate = mini_format(sound["format"])
    if adpcm:
        return decode(sound["data"], channels), channels, rate
    return list(struct.unpack("<%dh" % (len(sound["data"]) // 2), sound["data"])), channels, rate
