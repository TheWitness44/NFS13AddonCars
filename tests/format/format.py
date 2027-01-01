"""Converts the game's cars and one addon car made of game files, and compares the result with digests.json.

If something's different, the cars people already converted are out of date. Raise kCarsSince in src\\loader.cpp to the version
you're making, then run this with --update. If you give it an older converter, it also checks updating: cars that one converted
have to be kept, and come out the same as a full setup.
usage: python -X utf8 format.py <game folder> <empty work folder> [--exe converter.exe] [--update]
                                [--old older.exe [folder with addon cars]]"""
import json, os, re, shutil, subprocess, sys, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
DIGESTS = os.path.join(HERE, "digests.json")
game, work, *more = sys.argv[1:]
option = lambda name, usual=None: more[more.index(name) + 1] if name in more else usual
EXE = option("--exe", os.path.join(HERE, r"..\..\build\NFS13AddonCars.exe"))
OLD = option("--old")
SINCE = re.search(r'kCarsSince = "([^"]+)"', open(os.path.join(HERE, r"..\..\src\loader.cpp"), encoding="utf8").read())[1]


def convert(exe, addons, out, *options):
    done = subprocess.run([exe, "--game", game, "--addons", addons, "--out", out, "--stock-cars", *options], capture_output=True, encoding="utf8")
    assert " ready" in done.stdout, done.stdout + done.stderr
    return done.stdout


def digests(out):
    return {os.path.relpath(os.path.join(d, f), out).replace("\\", "/"): zlib.crc32(open(os.path.join(d, f), "rb").read())
            for d, _, fs in os.walk(out) for f in fs}


def made():
    """what the converter makes from the game's files"""
    addons, out = os.path.join(work, "addons"), os.path.join(work, "out")
    car = os.path.join(addons, "Test Car")
    os.makedirs(os.path.join(car, "kits", "Wide"))
    for f in ("VEH_122773_HI.BNDL", "VEH_122773_LO.BNDL"):
        shutil.copy(os.path.join(game, "VEHICLES", f), car)
        shutil.copy(os.path.join(game, "VEHICLES", f), os.path.join(car, "kits", "Wide"))
    convert(EXE, addons, out)
    return {f: v for f, v in digests(out).items() if f.startswith(("VEHICLES/VEH_", "SOUND/"))}


def update(addons):
    """sets up with an older version, then updates to this one"""
    first, out, fresh = (os.path.join(work, "update_" + n) for n in ("addons", "out", "full"))
    shutil.copytree(addons, first, ignore=lambda d, names: [n for n in names if d == addons and n[0] == "_"])
    convert(OLD, first, out)
    before = {f: os.stat(os.path.join(out, f)).st_mtime_ns for f in digests(out)}
    log = convert(EXE, first, out)
    again = [f for f in digests(out) if f.startswith("VEHICLES/VEH_") and os.stat(os.path.join(out, f)).st_mtime_ns != before.get(f)]
    got = digests(out)
    shutil.copytree(first, fresh + "_addons", ignore=shutil.ignore_patterns("_cache"))
    convert(EXE, fresh + "_addons", fresh)
    want = digests(fresh)
    wrong = sorted(f for f in got.keys() | want.keys() if got.get(f) != want.get(f))
    print("%s an update converts no car again: %d of %d car files written, %s" % (
        "FAIL" if again else "ok  ", len(again), sum(f.startswith("VEHICLES/VEH_") for f in got), log.strip().splitlines()[-1]))
    print("%s after it, %d files are as a full setup makes them %s" % ("FAIL" if wrong else "ok  ", len(got), wrong[:5] or ""))
    return bool(again or wrong)


bad = False
if OLD:
    at = more.index("--old") + 2
    bad = update(more[at] if at < len(more) and more[at][:2] != "--" else os.path.join(game, "addons"))
now = made()
if "--update" in more:
    json.dump({"since": SINCE, "files": now}, open(DIGESTS, "w"), indent=0, sort_keys=True)
known = json.load(open(DIGESTS))
changed = sorted(f for f in now.keys() | known["files"].keys() if now.get(f) != known["files"].get(f))
same = known["since"] == SINCE
print("%s %d converted files, %d differ from those of %s %s" % ("ok  " if same and not changed else "FAIL", len(now), len(changed), known["since"], changed[:5] or ""))
if changed or not same:
    print("raise kCarsSince and run this with --update" if same else "run this with --update")
sys.exit(bad or bool(changed) or not same)
