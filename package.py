r"""Packs the two downloads, the mod and the tool for car makers. Everything in them goes straight into the game's folder.

  python -I package.py <folder for the zips>

The plugin and the tool come from build\, the texts from release\, and the version from src\loader.cpp.
"""
import os
import re
import sys
import zipfile

ASI = os.path.dirname(os.path.abspath(__file__))
TEXTS = (".txt", ".ini", ".md")
LICENSES = [
    ("addons/_licenses/NFS13 Add-on Cars.txt", "LICENSE"),
    ("addons/_licenses/miniz.txt", "src/third_party/miniz/LICENSE"),
    ("addons/_licenses/stb_image.txt", "src/third_party/stb/LICENSE"),
]
MOD = LICENSES + [
    ("NFS13AddonCars.asi", "build/NFS13AddonCars.asi"),
    ("dinput8.dll", "release/loader/dinput8.dll"),
    ("dinput8.ini", "release/loader/dinput8.ini"),
    ("NFS13 Add-on Cars README.txt", "release/NFS13 Add-on Cars README.txt"),
    ("addons/README.txt", "release/addons/README.txt"),
    ("addons/MAKING_CARS.md", "release/addons/MAKING_CARS.md"),
    ("addons/DAMAGE.md", "release/addons/DAMAGE.md"),
    ("addons/TURBO_SOUNDS.md", "release/addons/TURBO_SOUNDS.md"),
    ("addons/_example/addon.ini", "release/addons/_example/addon.ini"),
    ("addons/_licenses/Ultimate ASI Loader.txt", "release/loader/LICENSE.txt"),
]
TOOL = LICENSES + [("NFS13AddonCars.exe", "build/NFS13AddonCars.exe")]


def read(path):
    with open(os.path.join(ASI, path), "rb") as f:
        return f.read()


def text(data, version):
    t = data.decode("utf-8").replace("\r\n", "\n").replace("{VERSION}", version)
    return t.replace("\n", "\r\n").encode("utf-8")


def pack(path, files, version):
    user = os.path.basename(os.path.expanduser("~")).lower().encode()
    entries = []
    for name, src in files:
        data = read(src)
        if name.endswith(TEXTS):
            data = text(data, version)
        elif name.startswith("NFS13AddonCars.") and version.encode() not in data:
            sys.exit("%s is not version %s: build it first" % (src, version))
        if user in data.lower():
            sys.exit("%s has your user name in it" % src)
        entries.append((name, data))
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for name, data in entries:
            z.writestr(name, data)
    print("%s: %d files, %.1f MB" % (path, len(entries), os.path.getsize(path) / 1e6))


def main(out):
    version = re.search(r'kAddonCarsVersion = "([\d.]+)"', read("src/loader.cpp").decode("utf-8")).group(1)
    os.makedirs(out, exist_ok=True)
    pack(os.path.join(out, "NFS13 Add-on Cars %s.zip" % version), MOD, version)
    pack(os.path.join(out, "NFS13 Add-on Cars %s car maker tool.zip" % version), TOOL, version)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
