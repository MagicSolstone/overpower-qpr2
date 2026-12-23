"""The player's own FLAC, MP3 and Ogg songs (src/decomp/music_files.c), without the game. Needs gcc or clang on Linux."""
import os
import shutil
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CC = shutil.which("gcc") or shutil.which("clang")
# Windows clears what it was given when there is no such file, and Linux leaves it alone; the player's songs were refused
# on Windows only, because the size read before was then 0. Here a failing stat does what Windows does.
LIKE_WINDOWS = """#include <string.h>
#include <sys/stat.h>
int __real_stat(const char *path, struct stat *st);
int __wrap_stat(const char *path, struct stat *st) { int r = __real_stat(path, st); if (r) memset(st, 0, sizeof *st); return r; }
"""


def crc(data, poly, bits):
    value = 0
    for byte in data:
        value ^= byte << (bits - 8)
        for _ in range(8):
            value = (value << 1 ^ (poly if value >> (bits - 1) else 0)) & ((1 << bits) - 1)
    return value


def flac(blocks=24):
    """A FLAC file of 4096 samples a block, 44.1 kHz stereo, each block one level."""
    info = struct.pack(">HH", 4096, 4096) + bytes(6) + (44100 << 44 | 1 << 41 | 15 << 36 | blocks * 4096).to_bytes(8, "big") + bytes(16)
    out = b"fLaC" + bytes([0x80, 0, 0, 34]) + info
    for n in range(blocks):
        head = bytes([0xFF, 0xF8, 0xC9, 0x18, n])
        head += bytes([crc(head, 7, 8)])
        frame = head + (b"\0" + struct.pack(">h", n * 100)) * 2
        out += frame + crc(frame, 0x8005, 16).to_bytes(2, "big")
    return out


@unittest.skipUnless(CC and os.name == "posix", "needs gcc or clang on Linux")
class MusicFiles(unittest.TestCase):
    def test_a_song_never_heard_before_is_decoded(self):
        with tempfile.TemporaryDirectory() as folder:
            home = Path(folder)
            (home / "Custom").mkdir()
            (home / "Custom" / "song.flac").write_bytes(flac())
            (home / "music.txt").write_text("+ Band | Song | song.flac\n", "utf-8")
            (home / "stat.c").write_text(LIKE_WINDOWS)
            subprocess.run([CC, "-O1", "-w", "-I", str(ROOT / "src/decomp"), str(ROOT / "tools/music_files_test.c"), str(ROOT / "src/decomp/music_files.c"),
                            str(home / "stat.c"), "-Wl,--wrap=stat", "-lm", "-o", str(home / "test")], check=True)
            env = {**os.environ, "RECOMP_FILE_OVERLAY": str(home), "QPR2_HOME": str(home)}
            for _ in range(2):          # made, then found again
                done = subprocess.run([str(home / "test"), "extras", "Custom/song.wav"], capture_output=True, text=True, env=env)
                self.assertIn("extra ", done.stdout, done.stderr)
                self.assertIn("-> 1 ", done.stdout, done.stderr)
                self.assertIn(f"{24 * 4096 * 4} data bytes", done.stdout, done.stderr)


if __name__ == "__main__":
    unittest.main()
