"""Adds, changes and removes addon cars one step at a time. Each step only converts what changed, and has to give the same files
as a full setup.
usage: python -X utf8 incremental.py <game folder> <folder with addon cars> <empty work folder> [converter.exe]
One of the addon cars needs Autosculpt and bodykits. Its folder's name is SCULPTED below."""
import glob, os, re, shutil, subprocess, sys, time
from concurrent.futures import ThreadPoolExecutor

G, A, W = sys.argv[1:4]
EXE = sys.argv[4] if len(sys.argv) > 4 else os.path.join(os.path.dirname(os.path.abspath(__file__)), r"..\..\build\NFS13AddonCars.exe")
SCULPTED = "Mercedes-Benz SLR McLaren 722 Edition"
T, OUT = os.path.join(W, "addons"), os.path.join(W, "out")
assert not os.path.exists(T), "the work folder is not empty"
cars = sorted(d for d in os.listdir(A) if os.path.isdir(os.path.join(A, d)) and d[0] != "_")
put = lambda name, to=None: shutil.copytree(os.path.join(A, name), os.path.join(T, to or name))
drop = lambda name: shutil.rmtree(os.path.join(T, name))
FIRST, LAST = cars[0], cars[-1]


def convert(addons, out, *more):
    t = time.time()
    log = subprocess.run([EXE, "--game", G, "--addons", addons, "--out", out, *more], capture_output=True, encoding="utf8").stdout
    return log, time.time() - t


def contents(addons, out):
    """the bytes of every file, without the stamp at the start of the Autosculpt file"""
    files = {}
    for d, _, fs in os.walk(out):
        for f in fs:
            files[os.path.relpath(os.path.join(d, f), out)] = open(os.path.join(d, f), "rb").read()
    files["induction"] = open(addons + r"\_cache\induction.ini", "rb").read()
    files["sculpt"] = open(addons + r"\_cache\sculpt_out.bin", "rb").read()[20:]
    return files


def edit(name, line):
    p = os.path.join(T, name, "addon.ini")
    text = open(p, encoding="utf8").read() if os.path.exists(p) else "[Addon]\n"
    open(p, "w", encoding="utf8").write(re.sub(r"(?i)\[addon\]", lambda m: m.group(0) + "\n" + line, text, count=1))


def second():
    """a copy of the car with Autosculpt, under a new number"""
    name = "AAA " + SCULPTED
    put(SCULPTED, name)
    p = os.path.join(T, name, "addon.ini")
    text = open(p, encoding="utf8").read()
    open(p, "w", encoding="utf8").write(re.sub(r"(?im)^\s*VehicleId\s*=.*$", "", text))


def shared_rims():
    to = os.path.join(T, "_parts", "rims", "NEW RIMS")
    os.makedirs(to)
    shutil.copy(G + r"\VEHICLES\VEH_1160480_HI.BNDL", to)


def damage(pattern, how):
    for p in glob.glob(os.path.join(W, pattern)):
        how(p)


STEPS = [
    ("all but the first and last car", lambda: [put(c) for c in cars[1:-1]], len(cars) - 2),
    ("add the first car", lambda: put(FIRST), 1),
    ("add the last car", lambda: put(LAST), 1),
    ("change a car's settings", lambda: edit(LAST, "Races = no"), 1),
    ("remove a car", lambda: drop(cars[1]), 0),
    ("a second car with Autosculpt, before the other", second, 2),
    ("remove it again", lambda: drop("AAA " + SCULPTED), 1),
    ("a converted file is gone", lambda: damage(r"out\VEHICLES\VEH_9122675_HI.BNDL", os.remove), 1),
    ("a damaged cache", lambda: (damage(r"addons\_cache\cars\*.bin", lambda p: open(p, "r+b").truncate(300)), edit(LAST, "")), len(cars) - 1),
    ("a damaged game index", lambda: (damage(r"addons\_cache\index.bin", lambda p: open(p, "r+b").truncate(1000)), put(cars[1])), 1),
    ("rims for all cars", shared_rims, len(cars)),
]
os.makedirs(T)
got, bad = [], 0
for k, (name, do, want) in enumerate(STEPS):
    do()
    log, took = convert(T, OUT)
    ready = re.search(r"(\d+) addon car\(s\) ready", log)
    kept = log.count("didn't change, so it's ready as it is")
    converted = int(ready.group(1)) - kept if ready else -1
    fresh = os.path.join(W, "full%d" % k)
    shutil.copytree(T, fresh, ignore=shutil.ignore_patterns("_cache"))
    got.append((name, converted, want, took, contents(T, OUT), fresh))
    again, _ = convert(T, OUT)
    if "nothing changed" not in again:
        bad += 1
        print("FAIL the next start converts again:", name)


def full(step):
    fresh = step[5]
    convert(fresh, fresh + "_out", "--force")
    return contents(fresh, fresh + "_out")


with ThreadPoolExecutor(4) as pool:
    for (name, converted, want, took, files, _), right in zip(got, pool.map(full, got)):
        wrong = sorted(f for f in files.keys() | right.keys() if files.get(f) != right.get(f))
        ok = not wrong and converted == want
        bad += not ok
        print("%s %-48s converted %d in %.1f s, %d files %s" % ("ok  " if ok else "FAIL", name, converted, took, len(files), wrong[:4] if wrong else "as in a full setup"))
sys.exit(bad != 0)
