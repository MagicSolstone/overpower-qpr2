"""Makes the ready-built download: the program, its own Python and the launcher,
so a player only adds a disc image.

    py -3 tools\\make_prebuilt.py v0.3.0 C:\\qpr2build

The second argument is a copy of this project in which setup_from_iso.py has
built the game. Put it somewhere without your user name in the path: the program
remembers the folders it was built in. Made on your own PC only (a build server
has no disc), into dist\\.

The program is translated from the game's code. No art, sound or tracks go in.
"""
import glob
import os
import shutil
import subprocess
import sys
import zipfile

import make_release

ROOT = make_release.ROOT
# game data never belongs in a release, built or not
GAME_DATA = (".xbe", ".iso", ".xiso", ".bog", ".rom", ".row", ".aid", ".kdt", ".bad",
             ".bah", ".qpr2")
LAUNCHER = ("LICENSE", "start.cmd", "launcher.pyw") + tuple(
    n for n in make_release.SHIPPED if n.startswith("tools/"))
RUNTIME_DLLS = ("msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll")
PYTHON_FILES = ("python.exe", "pythonw.exe", "python3.dll", "LICENSE.txt",
                "vcruntime140.dll", "vcruntime140_1.dll",
                "python%d%d.dll" % sys.version_info[:2])


def copy(source, folder, name=None):
    os.makedirs(folder, exist_ok=True)
    shutil.copy2(source, os.path.join(folder, name or os.path.basename(source)))


def add_python(folder):
    """The Python running this, without installed packages and tests."""
    for name in PYTHON_FILES:
        copy(os.path.join(sys.base_prefix, name), folder)
    skip = shutil.ignore_patterns("__pycache__", "site-packages", "test", "tests",
                                  "idlelib", "ensurepip", "turtledemo", "venv",
                                  "*.pdb", "demos")
    for name in ("DLLs", "Lib", "tcl"):
        shutil.copytree(os.path.join(sys.base_prefix, name), os.path.join(folder, name),
                        ignore=skip)


def runtime_folder():
    where = os.path.join(os.environ["ProgramFiles(x86)"], "Microsoft Visual Studio",
                         "Installer", "vswhere.exe")
    visual_studio = subprocess.check_output(
        [where, "-products", "*", "-latest", "-property", "installationPath"]).decode().strip()
    found = sorted(glob.glob(os.path.join(visual_studio, "VC", "Redist", "MSVC", "*", "x64",
                                          "Microsoft.VC*.CRT")))
    if not found:
        sys.exit("Microsoft's runtime files were not found")
    return found[-1]


def stage(built, folder, version):
    recomp = os.path.join(built, "recomp")
    runtime = os.path.join(recomp, "third_party", "xboxrecomp")
    for name in LAUNCHER:
        copy(os.path.join(ROOT, name), os.path.join(folder, os.path.dirname(name)))
    copy(os.path.join(ROOT, "installer", "START-HERE-ready.txt"), folder, "START-HERE.txt")

    program = os.path.join(folder, "recomp", "build-clean-v1", "Release")
    copy(os.path.join(recomp, "build-clean-v1", "Release", "qpr2_recomp.exe"), program)
    crt = runtime_folder()
    for name in RUNTIME_DLLS:
        copy(os.path.join(crt, name), program)
    tools = os.path.join(folder, "recomp", "tools")
    copy(os.path.join(recomp, "tools", "qpr2_runtime.psd1"), tools)
    copy(os.path.join(recomp, "tools", "prepare_qpr2_atv_archive.py"), tools)
    copy(os.path.join(recomp, "tools", "vendor", "bahhhd_extract.py"),
         os.path.join(tools, "vendor"))

    if os.path.exists(os.path.join(recomp, "ATTRIBUTION.md")):      # credits, as in the Linux package
        copy(os.path.join(recomp, "ATTRIBUTION.md"), folder)
    licences = os.path.join(folder, "licenses")
    for source, name in (
            (os.path.join(recomp, "LICENSE"), "qpr2-recomp.txt"),
            (os.path.join(recomp, "tools", "vendor", "BAHHHD_LICENSE"), "bahhhd-extract.txt"),
            (os.path.join(runtime, "LICENSE"), "xboxrecomp.txt"),
            (os.path.join(runtime, "NOTICE"), "xboxrecomp-NOTICE.txt"),
            (os.path.join(runtime, "LICENSES", "LGPL-2.1.txt"), "LGPL-2.1.txt")):
        copy(source, licences, name)
    for sdk in sorted(glob.glob("C:\\VulkanSDK\\*\\Licenses\\LICENSE.txt"))[-1:]:
        copy(sdk, licences, "vulkan-sdk.txt")

    add_python(os.path.join(folder, "python"))
    with open(os.path.join(folder, "prebuilt.txt"), "w") as f:
        f.write(version + "\n")    # the launcher: the program is built, and which release it is


def problems(folder):
    """Game data, or anything naming the person who built it."""
    user = os.environ.get("USERNAME", "").lower().encode()
    traces = [t for t in (b"\\users\\" + user, b"/users/" + user) if user]
    traces += [t.decode().encode("utf-16-le") for t in traces]
    found = []
    for path, _, files in os.walk(folder):
        for name in files:
            full = os.path.join(path, name)
            short = os.path.relpath(full, folder)
            if name.lower().endswith(GAME_DATA):
                found.append("game data: " + short)
            with open(full, "rb") as f:
                data = f.read().lower()
            if any(t in data for t in traces):
                found.append("your user folder is named in: " + short)
    return found


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    version, built = sys.argv[1], os.path.abspath(sys.argv[2])
    name = "overpower-" + version
    dist = os.path.join(ROOT, "dist")
    folder = os.path.join(dist, name)
    if os.path.exists(folder):
        sys.exit("remove this first: " + folder)
    stage(built, folder, version)
    bad = problems(folder)
    if bad:
        sys.exit("\n".join(bad) + "\nNothing was packaged; see " + folder)

    archive = os.path.join(dist, name + "-windows.zip")
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as made:
        for path, _, files in os.walk(folder):
            for file in files:
                full = os.path.join(path, file)
                made.write(full, os.path.relpath(full, dist))
    print("%s  (%d MB)" % (archive, os.path.getsize(archive) >> 20))
    compiler = make_release.inno_compiler()
    if compiler:
        icon = os.path.join(dist, "qpr2.ico")
        make_release.make_icon(icon)
        subprocess.check_call([compiler, "/Qp", "/DPrebuilt", "/DAppVersion=" + version,
                               "/DSource=" + folder, "/DIcon=" + icon, "/DOutput=" + dist,
                               os.path.join(ROOT, "installer", "qpr2.iss")])
        os.remove(icon)
        setup = os.path.join(dist, name + "-setup.exe")
        print("\n%s  (%d MB)" % (setup, os.path.getsize(setup) >> 20))
    shutil.rmtree(folder)


if __name__ == "__main__":
    main()
