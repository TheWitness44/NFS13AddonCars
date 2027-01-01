"""Makes a car folder and checks cars with the command line tools.
usage: python -X utf8 maker.py <game folder> <empty work folder> [converter.exe]"""
import os, re, shutil, subprocess, sys

game, work = sys.argv[1:3]
exe = sys.argv[3] if len(sys.argv) > 3 else os.path.join(os.path.dirname(os.path.abspath(__file__)), r"..\..\build\NFS13AddonCars.exe")
addons = os.path.join(work, "addons")
shutil.copytree(os.path.join(os.path.dirname(os.path.abspath(__file__)), r"..\..\release\addons\_example"), os.path.join(addons, "_example"))
bad = 0


def run(*args):
    p = subprocess.run([exe, *args, "--game", game], capture_output=True, encoding="utf8")
    return p.returncode, p.stdout


def check(what, ok, text=""):
    global bad
    bad += not ok
    print("ok  " if ok else "FAIL", what, "" if ok else text)


def ini(name, text):
    shutil.copytree(os.path.join(addons, "My Car"), os.path.join(addons, name))
    open(os.path.join(addons, name, "addon.ini"), "w").write(text)
    return run("--check-car", os.path.join(addons, name))


rc, text = run("--list-cars")
check("the game's cars", rc == 0 and len(text.splitlines()) == 63 and "122773  Mercedes" in text, text)
rc, text = run("--new-car", "My Car", "--from", "122773", "--addons", addons)
made = open(os.path.join(addons, "My Car", "addon.ini")).read()
check("a new car", rc == 0 and sorted(os.listdir(os.path.join(addons, "My Car"))) == ["VEH_122773_HI.BNDL", "VEH_122773_LO.BNDL", "addon.ini"]
      and re.search(r"(?m)^Name = My Car$", made) and re.search(r"(?m)^VehicleId = \d{7,8}$", made) and re.search(r"(?m)^Requires = \d", made), text)
check("not twice", run("--new-car", "My Car", "--from", "122773", "--addons", addons)[0] == 1)
check("nor from nothing", run("--new-car", "Other", "--from", "5", "--addons", addons)[0] == 1 and not os.path.exists(os.path.join(addons, "Other")))
rc, text = run("--check-car", os.path.join(addons, "My Car"))
check("it works as it is, and the check leaves it alone", rc == 0 and "My Car: works" in text and "PROBLEM" not in text and "note" not in text
      and len(os.listdir(os.path.join(addons, "My Car"))) == 3, text)
rc, text = ini("New", "[Addon]\nRequires = 9.0.0\nVehicleId = 9000001\n")
check("a car for a later version", rc == 1 and "needs NFS13 Add-on Cars 9.0.0" in text, text)
rc, text = ini("Typos", "[Addon]\nVehicelId = 5\n[Spoiler]\nNONE =\n")
check("typos in addon.ini", rc == 0 and "[addon] VehicelId" in text and "[spoiler]" in text and "has no VehicleId" in text, text)
open(os.path.join(addons, "Typos", "VEH_122773_HI.BNDL"), "r+b").truncate(1000)
rc, text = run("--check-car", os.path.join(addons, "Typos"))
check("a damaged file", rc == 1 and "PROBLEM" in text, text)
sys.exit(bad != 0)
