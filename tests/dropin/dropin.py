"""Drops in cars every way people do it (zips, loose files, two in a folder and so on) and checks where they end up.
usage: python -X utf8 dropin.py <game folder> <folder with addon cars to borrow files from> <empty work folder> [converter.exe]"""
import os, shutil, subprocess, sys, zipfile
G, A, W = sys.argv[1:4]
V = G + r"\VEHICLES"
car = lambda folder, n: os.path.join(A, folder, "VEH_%d_" % n)
P, C, R, S = car("McLaren P1", 122765), car("Porsche Carrera GT", 1085830), car("Audi R8 V10 plus", 122675), car("Toyota Supra", 122682)
T = os.path.join(W, "addons")
assert not os.path.exists(T), "the work folder is not empty"
def put(base,to,kinds=("HI","LO")):
    os.makedirs(to,exist_ok=True)
    for k in kinds: shutil.copy(base+k+".BNDL",to)
def zp(path,items,how=zipfile.ZIP_DEFLATED):
    os.makedirs(os.path.dirname(path),exist_ok=True)
    with zipfile.ZipFile(path,"w",how,compresslevel=1) as z:
        for n,src in items:
            z.writestr(n,src) if isinstance(src,bytes) else z.write(src,n)
hl=lambda b:[(os.path.basename(b+k+".BNDL"),b+k+".BNDL") for k in("HI","LO")]
# root
zp(T+r"\58e898-McLaren_P1_GTR (1).zip",[("P1 mod/Need for Speed(TM) Most Wanted/VEHICLES/"+n,s) for n,s in hl(P)]+[("P1 mod/setup.exe",b"MZ"),("P1 mod/readme.txt",b"hi"),("../../evil.ini",b"x")])
zp(T+r"\Backup inside.zip",[("Backup/"+os.path.basename(C)+k+".BNDL",V+"\\VEH_1085830_"+k+".BNDL") for k in("HI","LO")]+[("Mod/"+n,s) for n,s in hl(C)])
zp(T+r"\Wrong game.zip",[("CARS/GEOMETRY.BIN",b"x")]); zp(T+r"\Nested.zip",[("car.rar",b"x")]); zp(T+r"\Not a car.zip",[("a.txt",b"x")],zipfile.ZIP_LZMA)   # the way WinRAR and 7-Zip can make them
open(T+r"\Broken.zip","wb").write(open(T+r"\Nested.zip","rb").read()[:40]); open(T+r"\Some car.rar","wb").write(b"x")
put(R,T); shutil.copy(P+"LO.BNDL",T)                       # loose car; loose LO alone
# folders
zp(T+r"\Zip in folder\car.zip",[("x/"+n,s) for n,s in hl(S)])
put(P,T+r"\Unpacked by hand"); zp(T+r"\Unpacked by hand\orig.zip",hl(P))
put(P,T+r"\Two cars"); put(C,T+r"\Two cars")
put(P,T+r"\Pack\McLaren P1 LM"); put(C,T+r"\Pack\Carrera GT Zagato"); os.makedirs(T+r"\Pack\Carrera GT Zagato\sound"); open(T+r"\Pack\Carrera GT Zagato\addon.ini","w").write("[Addon]\nName = ZAGATO\n")
put(P,T+r"\Versions\with wing"); put(P,T+r"\Versions\no wing")
open(T+r"\Versions\with wing\VEH_122765_HI.BNDL","ab").write(b"\0"*16)
os.makedirs(T+r"\Empty"); put(C,T+"\\Voit\u00fcre \u8eca")

EXE = sys.argv[4] if len(sys.argv) > 4 else os.path.join(os.path.dirname(os.path.abspath(__file__)), r"..\..\build\NFS13AddonCars.exe")
run = lambda: subprocess.run([EXE, "--game", G, "--addons", T, "--out", os.path.join(W, "out")], capture_output=True, encoding="utf8").stdout
first, second = run(), run()
WANT = {"Audi R8 GT Spyder (add-on)", "Backup inside", "Carrera GT Zagato", "McLaren P1 GTR", "Pack", "Porsche 918 Spyder Concept (add-on)", "Two cars",
        "Unpacked by hand", "Versions", "Voit\u00fcre \u8eca", "Zip in folder", "Empty"}
have = {d for d in os.listdir(T) if os.path.isdir(os.path.join(T, d)) and d[0] != "_"}
every = [f for _, _, fs in os.walk(T) for f in fs]
checks = {
    "folders": have == WANT,
    "eleven cars": "11 add-on car(s) ready" in first,
    "nothing moves the second time": "nothing changed" in second and "moved into" not in second and "unpacked into" not in second,
    "the mod is used, not the backup": "Backup inside: it holds" not in first,
    "no programs unpacked": "setup.exe" not in every,
    "nothing outside the folder": os.listdir(W).count("evil.ini") == 0,
    "used zips put away": len(os.listdir(T + r"\_unpacked")) == 3,
}
for name in ("Broken.zip", "Nested.zip", "Not a car.zip", "Some car.rar", "Wrong game.zip", "VEH_122765_LO.BNDL", "Empty"):
    checks["says why: " + name] = "  %s: " % name in first
for name, ok in checks.items():
    print("ok  " if ok else "FAIL", name)
sys.exit(not all(checks.values()))
