"""Checks that an addon car gets the races its addon.ini asks for, and that nobody else's races change.
usage: python -X utf8 races.py <game folder> <empty work folder> [converter.exe]"""
import os, shutil, struct, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
import bnd2

G, W = sys.argv[1:3]
EXE = sys.argv[3] if len(sys.argv) > 3 else os.path.join(HERE, r"..\..\build\NFS13AddonCars.exe")
LISTS, NUMBER = 0x01000000000F30F7, 9000001
SLS, P1_BASE, POLICE = 122773, 122765, 122713


def races(folder):
    """every race list: the car number, what the list says about it, and the type it points to"""
    res = bnd2.Bundle(os.path.join(folder, r"GAMELOGIC\GAMEPLAY.BNDL")).by_id()[LISTS]
    b = res.block(0)
    types = {at & 0x7FFFFFFF: rid for rid, at, _ in res.imports()}
    lists = []
    for at in struct.unpack_from("<%dI" % struct.unpack_from("<I", b, 0x14)[0], b, 0x18):
        start, count = struct.unpack_from("<IH", b, at + 0x10)
        lists.append([(struct.unpack_from("<I", b, p + 12)[0], b[p + 16:p + 44], types.get(p)) for p in range(start, start + 44 * count, 44)])
    return lists


CASES = [("nothing set", SLS, "", SLS), ("yes", SLS, "Races = yes", SLS), ("no", SLS, "Races = no", 0),
         ("another car's", SLS, "Races = %d" % P1_BASE, P1_BASE), ("no such car", SLS, "Races = 5", SLS),
         ("not a number", SLS, "Races = McLaren", SLS), ("a police car", POLICE, "Races = %d" % SLS, SLS)]
vanilla, bad = races(G), 0
for name, donor, line, want in CASES:
    addons, out = os.path.join(W, name, "addons"), os.path.join(W, name, "out")
    os.makedirs(os.path.join(addons, "Car"))
    for k in ("HI", "LO"):
        shutil.copy(G + r"\VEHICLES\VEH_%d_%s.BNDL" % (donor, k), os.path.join(addons, "Car"))
    open(os.path.join(addons, "Car", "addon.ini"), "w").write("[Addon]\nVehicleId = %d\n%s\n" % (NUMBER, line))
    log = subprocess.run([EXE, "--game", G, "--addons", addons, "--out", out], capture_output=True, encoding="utf8").stdout
    ok = "1 addon car(s) ready" in log and ("so it gets the original car's" in log) == (name in ("no such car", "not a number"))
    got = races(out) if ok else []
    for old, new in zip(vanilla, got):
        ok &= [e for e in new if e[0] != NUMBER] == old
        ok &= [e[1:] for e in new if e[0] == NUMBER] == [e[1:] for e in old if e[0] == want]
    count = sum(e[0] == NUMBER for es in got for e in es)
    ok &= len(got) == len(vanilla) and (count > 0) == (want > 0)
    print("ok  " if ok else "FAIL", "%s: %d races" % (name, count))
    if not ok:
        bad += 1
        print(log)
sys.exit(bad != 0)
