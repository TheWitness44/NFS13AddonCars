"""Checks that the converted files have what the TUNING pages need: a complete file for every engine sound in the menu, and the
car's number and tire sizes in every car file.
usage: python -X utf8 tuning.py <game folder> <folder with addon cars to borrow files from> <empty work folder> [converter.exe]
The car it borrows needs a custom engine sound. Its folder's name is LOUD below."""
import glob, os, re, shutil, struct, subprocess, sys, zlib
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
import bnd2

G, A, W = sys.argv[1:4]
EXE = sys.argv[4] if len(sys.argv) > 4 else os.path.join(HERE, r"..\..\build\NFS13AddonCars.exe")
LOUD = "Lexus IS300"
SOUND_MENU = 0xFF000003
root = lambda car: zlib.crc32(b"%d_vehiclesound" % car)
assert not os.path.exists(os.path.join(W, "plain")), "the work folder is not empty"


def menu(out):
    """the cars you can pick in ENGINE SOUND"""
    b = bnd2.Bundle(out + r"\GAMELOGIC\GAMEPLAY.BNDL")
    d = next(r for r in b.resources if r.id == 0x10000000017D1C0).block(0)
    u = lambda o: struct.unpack_from("<I", d, o)[0]
    for k in range(struct.unpack_from("<H", d, 20)[0]):
        group = u(u(16) + 4 * k)
        if u(group + 12) == SOUND_MENU:
            return [u(u(u(group + 16) + 4 * n) + 28) for n in range(d[group + 20])]
    return []


def streams(path):
    head = open(path, "rb").read(0x70)
    return [head[0x34 + 15 * k:0x43 + 15 * k].split(b"\0")[0].decode() for k in range(4)]


def loads(path, asked=("SOUND", "SOUNDGLOBAL")):
    """Whether the game finds a pool for every resource when it's asked for these streams. Same as 0xAD6AE0, this looks at as many of
    the file's streams as it was asked for. Resources of one stream are next to each other, starting with the first stream (0xAD9910)."""
    names, rows = streams(path), [r.stream for r in bnd2.Bundle(path).resources]
    pools = [name if name in asked else None for name in names[:len(asked)]]
    return all(s < len(asked) and pools[s] for s in rows) and rows == sorted(rows) and rows[:1] == [0]


def sound(path):
    """the ids in a file's engine sound, and the ones it uses from somewhere else"""
    mine = [k for k, name in enumerate(streams(path)) if name in ("SOUND", "SOUNDGLOBAL")]
    rows = [r for r in bnd2.Bundle(path).resources if r.stream in mine]
    ids = {r.id for r in rows}
    return ids, {i[0] for r in rows for i in r.imports()} - ids


def case(name, sounds, whose, *flags):
    addons, out = os.path.join(W, name, "addons"), os.path.join(W, name, "out")
    shutil.copytree(os.path.join(A, LOUD), os.path.join(addons, LOUD))
    for s in sounds:
        shutil.copytree(os.path.join(A, LOUD, "sound"), os.path.join(addons, "_sounds", s))
    os.makedirs(os.path.join(addons, "_sounds", "Empty"))
    run = lambda: subprocess.run([EXE, "--game", G, "--addons", addons, "--out", out, *flags], capture_output=True, encoding="utf8").stdout
    log, bad = run(), []
    if "nothing changed" not in run():
        bad.append("the next start converts again")
    if "_sounds\\Empty left out" not in log:
        bad.append("nothing is said about the empty folder")
    offered = menu(out)
    stock = [n for n in offered if n and os.path.exists(G + r"\VEHICLES\VEH_%d_HI.BNDL" % n)]
    if offered[:1] != [0] or len(set(offered)) != len(offered) or len(stock) < 40 or len(offered) != 1 + whose + len(stock):
        bad.append("the menu offers %d sounds, %d of them the game's" % (len(offered) - 1, len(stock)))
    known = set()
    for n in stock:
        known |= sound(G + r"\VEHICLES\VEH_%d_HI.BNDL" % n)[1]
    for n in offered[1:]:
        rel = r"VEHICLES\SND_%d.BNDL" % n
        path = os.path.join(out, rel)
        if not os.path.exists(path):
            bad.append("no file for the sound of %d" % n)
            continue
        if not loads(path):
            bad.append("the game would crash on the sound file of %d" % n)
        ids, others = sound(path)
        if root(n) not in ids or others - known:
            bad.append("the sound of %d isn't complete" % n)
    for path in glob.glob(out + r"\VEHICLES\VEH_*.BNDL"):
        n = int(re.search(r"VEH_(\d+)_", path)[1])
        spec = bnd2.Bundle(path).by_id()[(0x01020001 if "_LO" in path else 0x01010001) << 32 | n].block(0)
        whose_file, *tyres = struct.unpack_from("<I4B", spec, 0x28)
        if whose_file != n or not (all(100 < t < 180 for t in tyres[::2]) and all(20 < t < 80 for t in tyres[1::2])):
            bad.append("%s says it is of %d with tyres %s" % (os.path.basename(path), whose_file, tyres))
    # adding or removing a sound folder counts as a change, but the car itself stays the same
    if sounds:
        shutil.rmtree(os.path.join(addons, "_sounds", sounds[0]))
        again = run()
        if len(menu(out)) != len(offered) - 1 or "didn't change, so it's ready as it is" not in again:
            bad.append("a sound folder taken out")
    return name, bad, log


CASES = [("plain", [], 1), ("folders", ["One", "Two"], 3), ("in the mods folder", ["One"], 2, "--merge")]
wrong = 0
with ThreadPoolExecutor(3) as pool:
    for name, bad, log in pool.map(lambda c: case(*c), CASES):
        wrong += bool(bad)
        print("FAIL" if bad else "ok  ", name, *bad[:4], sep="  ")
sys.exit(wrong != 0)
