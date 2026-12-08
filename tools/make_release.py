"""Makes the Windows download: dist\\qpr2-<version>-windows.zip.

    py -3 tools\\make_release.py v0.1.0

The zip is exactly what is committed (our own code, patches, launcher, map
editor), so nothing from your disc or your PC can slip in. It is checked
anyway before it counts as made. Add --uncommitted to try changes first.
"""
import os
import re
import subprocess
import sys
import tempfile
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# game data, programs and pictures never belong in a release
FORBIDDEN = (".xbe", ".iso", ".xiso", ".exe", ".dll", ".bog", ".rom", ".row", ".aid",
             ".kdt", ".bmp", ".png", ".jpg", ".bin", ".zip", ".bad", ".bah", ".qpr2")
NEEDED = ("start.cmd", "install-tools.cmd", "START-HERE.txt", "launcher.pyw",
          "tools/setup_from_iso.py", "tools/track_editor.py", "LICENSE")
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
        print("note: changes that are not committed are not in the zip")
    subprocess.check_call(["git", "-C", ROOT, "archive", "--format=zip",
                           "--prefix=" + name + "/", "-o", path, source])
    problems = []
    with zipfile.ZipFile(path) as made:
        files = [i.filename for i in made.infolist() if not i.is_dir()]
        for file in files:
            if file.lower().endswith(FORBIDDEN):
                problems.append("should not be in a release: " + file)
            found = ADDRESS.search(made.read(file))
            if found:
                problems.append("an e-mail address in " + file)
        problems += ["missing: " + n for n in NEEDED if name + "/" + n not in files]
    if problems:
        os.remove(path)
        sys.exit("\n".join(problems))
    print("%s  (%d files, %d KB)" % (path, len(files), os.path.getsize(path) // 1024))


if __name__ == "__main__":
    main()
