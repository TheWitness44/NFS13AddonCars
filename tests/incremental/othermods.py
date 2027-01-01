"""Has another mod in the game's folder write a file between two starts (NFS13 Car Performance Mods does that after every setup).
Only a car that changed should get converted again.
usage: python -X utf8 othermods.py <game folder> <empty work folder> [converter.exe]"""
import os, shutil, subprocess, sys

G, W = sys.argv[1:3]
EXE = sys.argv[3] if len(sys.argv) > 3 else os.path.join(os.path.dirname(os.path.abspath(__file__)), r"..\..\build\NFS13AddonCars.exe")
game, addons, out = (os.path.join(W, n) for n in ("game", "addons", "out"))
for d in os.listdir(G):   # hard links, so nothing gets copied. The work folder has to be on the same drive as the game
    if os.path.isdir(os.path.join(G, d)) and d.isupper():
        shutil.copytree(os.path.join(G, d), os.path.join(game, d), copy_function=os.link)
screen = os.path.join(game, "OtherMod", "SCREENS", "371621.BNDL")
os.makedirs(os.path.dirname(screen))
shutil.copy(os.path.join(G, r"UI\SCREENS2\371621.BNDL"), screen)
for name, car in (("One", 122773), ("Two", 122682)):
    os.makedirs(os.path.join(addons, name))
    for end in ("HI", "LO"):
        shutil.copy(os.path.join(G, "VEHICLES", "VEH_%d_%s.BNDL" % (car, end)), os.path.join(addons, name))


def convert():
    """the cars whose files got written"""
    written = lambda: {f: os.stat(os.path.join(out, "VEHICLES", f)).st_mtime_ns for f in os.listdir(os.path.join(out, "VEHICLES"))}
    before = written() if os.path.exists(out) else {}
    log = subprocess.run([EXE, "--game", game, "--addons", addons, "--out", out], capture_output=True, encoding="utf8").stdout
    assert "2 add-on car(s) ready" in log, log
    return len({f.split("_")[1] for f, t in written().items() if f.startswith("VEH_") and before.get(f) != t})


first = convert()
open(screen, "ab").write(b"\0" * 16)
open(os.path.join(addons, "Two", "addon.ini"), "w").write("[Addon]\nVehicleId = 9000001\n")
again = convert()
print("ok  " if (first, again) == (2, 1) else "FAIL", "cars converted: %d, then %d" % (first, again))
sys.exit((first, again) != (2, 1))
