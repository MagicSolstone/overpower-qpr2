"""Makes a Windows test build on Linux, where no Windows PC with Microsoft's compiler is at hand.

    python3 tools/make_windows_test.py v1.0.14-test16 qpr2_recomp.exe overpower-v1.0.13-windows.zip dist

qpr2_recomp.exe is built with MinGW (docs/releases.md says how); the zip is an earlier release made on Windows, from which
only Python, the licences and the recomp's own tools are taken. Makes the folder and the zip; the installer is then compiled
from the folder with installer/qpr2.iss. 1.0.14 was released from it; on a Windows PC use tools\\make_prebuilt.py.
"""
import os
import shutil
import subprocess
import sys
import zipfile

import make_prebuilt
import make_release

ROOT = make_release.ROOT


def main():
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    version, program, before, dist = sys.argv[1:]
    folder = os.path.join(dist, "overpower-" + version)
    if os.path.exists(folder):
        sys.exit("remove this first: " + folder)
    os.makedirs(folder)
    with zipfile.ZipFile(before) as old:
        top = old.namelist()[0].split("/")[0] + "/"
        for name in old.namelist():
            short = name[len(top):]
            if short.startswith(("python/", "licenses/", "recomp/tools/")) or short == "ATTRIBUTION.md":
                if name.endswith("/"):
                    continue
                target = os.path.join(folder, short)
                os.makedirs(os.path.dirname(target), exist_ok=True)
                with old.open(name) as source, open(target, "wb") as made:
                    shutil.copyfileobj(source, made)
    for name in make_prebuilt.LAUNCHER:
        make_prebuilt.copy(os.path.join(ROOT, name), os.path.join(folder, os.path.dirname(name)))
    make_prebuilt.copy(os.path.join(ROOT, "installer", "START-HERE-ready.txt"), folder, "START-HERE.txt")
    where = os.path.join(folder, "recomp", "build-clean-v1", "Release")
    make_prebuilt.copy(program, where, "qpr2_recomp.exe")
    subprocess.check_call(["x86_64-w64-mingw32-strip", "--strip-debug", os.path.join(where, "qpr2_recomp.exe")])
    with open(os.path.join(folder, "prebuilt.txt"), "w") as f:
        f.write(version + "\n")
    bad = make_prebuilt.problems(folder)
    if bad:
        sys.exit("\n".join(bad))
    make_release.make_icon(os.path.join(dist, "qpr2.ico"))
    archive = os.path.join(dist, "overpower-%s-windows.zip" % version)
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as made:
        for path, _, files in os.walk(folder):
            for file in files:
                full = os.path.join(path, file)
                made.write(full, os.path.relpath(full, dist))
    print(archive, os.path.getsize(archive) >> 20, "MB")


if __name__ == "__main__":
    main()
