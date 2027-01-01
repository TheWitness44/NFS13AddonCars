"""Gives cars rims every way the mod can, and checks what's in each car file.
usage: python -X utf8 rims.py <game folder> <folder with addon cars to borrow files from> <empty work folder> [converter.exe]"""
import glob, os, re, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from carfile import load, problems

G, A, W = sys.argv[1:4]
EXE = sys.argv[4] if len(sys.argv) > 4 else os.path.join(os.path.dirname(os.path.abspath(__file__)), r"..\..\build\NFS13AddonCars.exe")
CAR, NUMBER = "McLaren P1", 122765
assert not os.path.exists(os.path.join(W, "all")), "the work folder is not empty"
stock = lambda n: G + r"\VEHICLES\VEH_%d_HI.BNDL" % n


def rim(folder, name, n, *more):
    to = os.path.join(folder, "rims", name)
    os.makedirs(to)
    shutil.copy(stock(n), to)
    for f in more:
        open(os.path.join(to, f), "wb").close()


def case(name, setup, options, *flags):
    work = os.path.join(W, name)
    car = os.path.join(work, "addons", CAR)
    os.makedirs(car)
    for k in ("HI", "LO"):
        shutil.copy(os.path.join(A, CAR, "VEH_%d_%s.BNDL" % (NUMBER, k)), car)
    setup(os.path.join(work, "addons"), car)
    log = subprocess.run([EXE, "--game", G, "--addons", os.path.join(work, "addons"), "--out", os.path.join(work, "out"), *flags],
                         capture_output=True, encoding="utf8").stdout
    bad = [] if "1 add-on car(s) ready" in log else ["the car isn't ready"]
    shown = re.search(r"(\d+) rims", log)
    if int(shown[1] if shown else 0) != options:
        bad.append("%s rims in the menu, not %d" % (shown[1] if shown else 0, options))
    shared = os.path.join(work, r"out\VEHICLES\VEHICLETEX.BNDL")
    if os.path.exists(shared) != (options > 0):
        bad.append("the shared textures")
    textures = load(shared) if os.path.exists(shared) else {}
    if textures and not set(load(G + r"\VEHICLES\VEHICLETEX.BNDL")) <= set(textures):
        bad.append("the game's own textures are missing")
    files = glob.glob(os.path.join(work, r"out\VEHICLES\VEH_*.BNDL"))
    for f in files:
        bad += problems(f, textures, max(options - 1, 0))
    return name, bad, log


def ini(car, text):
    open(os.path.join(car, "addon.ini"), "w").write("[Addon]\nName = P1\n" + text)


def both(addons, car):
    rim(car, "OWN", 393276)
    rim(os.path.join(addons, "_parts"), "SHARED", 392074)


def many(addons, car):
    for k in range(33):
        rim(car, "R%02d" % k, 393276 if k % 2 else 392074)


CASES = [
    ("all", lambda a, c: None, 13),
    ("no game rims", lambda a, c: None, 0, "--no-game-rims"),
    ("own and shared", both, 3, "--no-game-rims"),
    ("own, shared and the game's", both, 15),
    ("Offer own", lambda a, c: (both(a, c), ini(c, "[Rims]\nOffer = own\n")), 2),
    ("Offer none", lambda a, c: (both(a, c), ini(c, "[Rims]\nOffer = none\n")), 0),
    ("one of the game's replaced", lambda a, c: rim(c, "dB5", 393276), 13),
    ("too many", many, 32, "--no-game-rims"),
    ("a broken file", lambda a, c: (both(a, c), rim(c, "BAD", 393276), open(os.path.join(c, "rims", "BAD", "VEH_393276_HI.BNDL"), "wb").write(b"x")), 3, "--no-game-rims"),
]
wrong = 0
with ThreadPoolExecutor(3) as pool:
    for name, bad, log in pool.map(lambda c: case(*c), CASES):
        wrong += bool(bad)
        print("FAIL" if bad else "ok  ", name, *bad[:4])
        for line in log.splitlines():
            if "rims" in line and "Customize" not in line:
                print("      " + line.strip())
sys.exit(wrong != 0)
