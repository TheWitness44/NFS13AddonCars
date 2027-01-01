r"""Packs the download. Everything in the zip goes straight into the game's folder.

  python -I package.py <folder for the zip>

The plugin and the tool come from build\, the texts from release\, and the version from src\loader.cpp.
"""
import os
import re
import sys
import zipfile

ASI = os.path.dirname(os.path.abspath(__file__))
TEXTS = (".txt", ".ini", ".md")
FILES = [
    ("NFS13AddonCars.asi", "build/NFS13AddonCars.asi"),
    ("NFS13AddonCars.exe", "build/NFS13AddonCars.exe"),
    ("dinput8.dll", "release/loader/dinput8.dll"),
    ("dinput8.ini", "release/loader/dinput8.ini"),
    ("NFS13 Add-on Cars README.txt", "release/NFS13 Add-on Cars README.txt"),
    ("addons/README.txt", "release/addons/README.txt"),
    ("addons/MAKING_CARS.md", "release/addons/MAKING_CARS.md"),
    ("addons/DAMAGE.md", "release/addons/DAMAGE.md"),
    ("addons/TURBO_SOUNDS.md", "release/addons/TURBO_SOUNDS.md"),
    ("addons/_example/addon.ini", "release/addons/_example/addon.ini"),
    ("addons/_licenses/NFS13 Add-on Cars.txt", "LICENSE"),
    ("addons/_licenses/Ultimate ASI Loader.txt", "release/loader/LICENSE.txt"),
    ("addons/_licenses/miniz.txt", "src/third_party/miniz/LICENSE"),
    ("addons/_licenses/stb_image.txt", "src/third_party/stb/LICENSE"),
]


def read(path):
    with open(os.path.join(ASI, path), "rb") as f:
        return f.read()


def text(data, version):
    t = data.decode("utf-8").replace("\r\n", "\n").replace("{VERSION}", version)
    return t.replace("\n", "\r\n").encode("utf-8")


def main(out):
    version = re.search(r'kAddonCarsVersion = "([\d.]+)"', read("src/loader.cpp").decode("utf-8")).group(1)
    user = os.path.basename(os.path.expanduser("~")).lower().encode()
    path = os.path.join(out, "NFS13 Add-on Cars %s.zip" % version)
    entries = []
    for name, src in FILES:
        data = read(src)
        if name.endswith(TEXTS):
            data = text(data, version)
        elif name.startswith("NFS13AddonCars.") and version.encode() not in data:
            sys.exit("%s is not version %s: build it first" % (src, version))
        if user in data.lower():
            sys.exit("%s has your user name in it" % src)
        entries.append((name, data))
    os.makedirs(out, exist_ok=True)
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for name, data in entries:
            z.writestr(name, data)
    print("%s: %d files, %.1f MB" % (path, len(entries), os.path.getsize(path) / 1e6))


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
