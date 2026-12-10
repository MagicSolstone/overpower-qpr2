"""Makes the Windows downloads in dist\\: a zip and, with Inno Setup installed,
qpr2-<version>-setup.exe.

    py -3 tools\\make_release.py v0.1.0

Only the files listed in SHIPPED go in, as they are committed, so nothing from
your disc or your PC can slip in and notes and developer tools stay out. It is
checked anyway before it counts as made. Add --uncommitted to try changes first.
"""
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# everything a player needs, and nothing else
SHIPPED = ("START-HERE.txt", "LICENSE", "start.cmd", "install-tools.cmd", "launcher.pyw",
           "patches", "src", "play-linux.sh",
           # setting up, and the map editor
           "tools/setup_from_iso.py", "tools/xiso.py", "tools/linux_support.py", "tools/track_editor.py",
           "tools/track_editor.html", "tools/editor3d.js", "tools/models.py",
           "tools/terrain.py", "tools/track_data.py", "tools/track_view.py", "tools/modpack.py",
           "tools/vehicles.py", "tools/vehicle_editor.html", "tools/meshio.py", "tools/anim.py", "tools/romwalk.py")
# game data, programs and pictures never belong in a release
FORBIDDEN = (".xbe", ".iso", ".xiso", ".exe", ".dll", ".bog", ".rom", ".row", ".aid",
             ".kdt", ".bmp", ".png", ".jpg", ".bin", ".zip", ".bad", ".bah", ".qpr2")
# an address that is not GitHub's or a "noreply" one
ADDRESS = re.compile(rb"[A-Za-z0-9._+-]+@(?!users\.noreply|anthropic\.com)[A-Za-z0-9-]+\.(?:me|com|net|org)\b")


def working_tree():
    """What a commit of everything would hold, without making one: it is put
    together in a separate index, so yours is not touched."""
    with tempfile.TemporaryDirectory() as folder:
        env = dict(os.environ, GIT_INDEX_FILE=os.path.join(folder, "index"))
        git = ["git", "-C", ROOT, "-c", "core.safecrlf=false"]
        subprocess.check_call(git + ["add", "-A"], env=env)
        return subprocess.check_output(git + ["write-tree"], env=env).decode().strip()


def make_icon(path, size=256):
    """Our own mark, the launcher's speed stripes: no game art."""
    rows = bytearray()
    for y in range(size):
        rows.append(0)
        for x in range(size):
            along = x + (y - size // 2) // 2        # leaning stripes
            colour = (16, 18, 24, 255)
            for start, stripe in ((48, (255, 122, 26)), (108, (255, 176, 103)),
                                  (168, (255, 122, 26))):
                if start <= along < start + 40 and 32 <= y < size - 32:
                    colour = stripe + (255,)
            rows += bytes(colour)

    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data
                + struct.pack(">I", zlib.crc32(kind + data)))

    png = (b"\x89PNG\r\n\x1a\n"
           + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(bytes(rows), 9)) + chunk(b"IEND", b""))
    with open(path, "wb") as f:       # an .ico holding one 256-pixel PNG
        f.write(struct.pack("<HHHBBBBHHII", 0, 1, 1, 0, 0, 0, 0, 1, 32, len(png), 22) + png)


def inno_compiler():
    folders = [os.environ.get(v, "") for v in ("ProgramFiles(x86)", "ProgramFiles")]
    folders.append(os.path.join(os.environ.get("LOCALAPPDATA", ""), "Programs"))
    for folder in folders:
        path = os.path.join(folder, "Inno Setup 6", "ISCC.exe")
        if folder and os.path.exists(path):
            return path
    return shutil.which("iscc")


def make_installer(compiler, version, archive, name, dist):
    """From the checked zip, so both downloads hold the same files."""
    with tempfile.TemporaryDirectory() as folder:
        with zipfile.ZipFile(archive) as made:
            made.extractall(folder)
        icon = os.path.join(folder, "qpr2.ico")
        make_icon(icon)
        subprocess.check_call([compiler, "/Qp", "/DAppVersion=" + version,
                               "/DSource=" + os.path.join(folder, name),
                               "/DIcon=" + icon, "/DOutput=" + dist,
                               os.path.join(ROOT, "installer", "qpr2.iss")])
    return os.path.join(dist, "qpr2-%s-setup.exe" % version)


def main():
    args = [a for a in sys.argv[1:] if a != "--uncommitted"]
    if len(args) != 1 or not re.fullmatch(r"v\d+\.\d+\.\d+[\w.-]*", args[0]):
        sys.exit(__doc__)
    name = "qpr2-" + args[0]
    dist = os.path.join(ROOT, "dist")
    os.makedirs(dist, exist_ok=True)
    path = os.path.join(dist, name + "-windows.zip")
    source = "HEAD"
    if "--uncommitted" in sys.argv:
        source = working_tree()
    elif subprocess.check_output(["git", "-C", ROOT, "status", "--porcelain"]).strip():
        print("note: changes that are not committed are not in the download")
    subprocess.check_call(["git", "-C", ROOT, "archive", "--format=zip",
                           "--prefix=" + name + "/", "-o", path, source, "--", *SHIPPED])
    problems = []
    with zipfile.ZipFile(path) as made:
        files = [i.filename for i in made.infolist() if not i.is_dir()]
        for file in files:
            if file.lower().endswith(FORBIDDEN):
                problems.append("should not be in a release: " + file)
            if ADDRESS.search(made.read(file)):
                problems.append("an e-mail address in " + file)
        problems += ["missing: " + n for n in SHIPPED
                     if not any(f == name + "/" + n or f.startswith(name + "/" + n + "/")
                                for f in files)]
    if problems:
        os.remove(path)
        sys.exit("\n".join(problems))
    print("%s  (%d files, %d KB)" % (path, len(files), os.path.getsize(path) // 1024))
    compiler = inno_compiler()
    if not compiler:
        print("no installer: Inno Setup 6 is not installed")
        return
    setup = make_installer(compiler, args[0], path, name, dist)
    print("%s  (%d KB)" % (setup, os.path.getsize(setup) // 1024))


if __name__ == "__main__":
    main()
