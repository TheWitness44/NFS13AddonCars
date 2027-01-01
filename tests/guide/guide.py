"""Checks that every setting, link and option in MAKING_CARS.md and _example\\addon.ini really exists.
usage: python -X utf8 guide.py <game folder> <empty work folder> [converter.exe]"""
import os, re, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ADDONS = os.path.join(HERE, r"..\..\release\addons")
game, work = sys.argv[1:3]
EXE = sys.argv[3] if len(sys.argv) > 3 else os.path.join(HERE, r"..\..\build\NFS13AddonCars.exe")
version = re.search(r'kAddonCarsVersion = "([\d.]+)"', open(os.path.join(HERE, r"..\..\src\loader.cpp"), encoding="utf8").read())[1]
read = lambda name: open(os.path.join(ADDONS, name), encoding="utf8").read().replace("{VERSION}", version)
guide, example = read("MAKING_CARS.md"), read(r"_example\addon.ini")
bad = []


def check(ini, name):
    """puts these settings on a stock car and has the program check it"""
    car = os.path.join(work, name)
    os.makedirs(car)
    shutil.copy(os.path.join(game, "VEHICLES", "VEH_122675_HI.BNDL"), car)
    open(os.path.join(car, "addon.ini"), "w", encoding="utf8").write(ini)
    p = subprocess.run([EXE, "--check-car", car, "--game", game], capture_output=True, encoding="utf8")
    return [name + ": " + line for line in p.stdout.splitlines() if "isn't something this version knows" in line or line.startswith("PROBLEM")]


blocks = [re.sub(r"^   ", "", b, flags=re.M) for b in re.findall(r"^ *```ini\n(.*?)^ *```", guide, re.M | re.S)]
settings = [b for b in blocks if "[Body]" not in b]   # that one is for stats.ini
# turn on every setting in the example
settings.append(re.sub(r"^; (?=\[[\w ]+\]$|\w+( \w+)* =)", "", example, flags=re.M))
with ThreadPoolExecutor(4) as pool:
    for found in pool.map(check, settings, ["block %d" % k for k in range(len(settings))]):
        bad += found

options = open(os.path.join(HERE, r"..\..\src\cli.cpp"), encoding="utf8").read()
for option in sorted(set(re.findall(r"(?<![\w-])--[a-z][a-z-]+", guide))):
    if 'L"%s"' % option not in options:
        bad.append(option + " is not an option of the program")
slug = lambda h: re.sub(r"[^\w -]", "", h.lower()).replace(" ", "-")
headings = {slug(h) for h in re.findall(r"^#+ (.*)$", guide, re.M)}
for link in re.findall(r"\]\(([^)]+)\)", guide):
    if link[0] == "#" and link[1:] not in headings or not re.match("#|https:", link) and not os.path.exists(os.path.join(ADDONS, link)):
        bad.append(link + " leads nowhere")
print("\n".join("BAD  " + b for b in bad) or "ok   %d settings blocks, the options and the links" % len(settings))
sys.exit(bool(bad))
