"""Gives every vanilla car rims and tuning, then checks their files, the menu's lists and how much memory they need.
usage: python -X utf8 stock.py <game folder> <empty work folder> [converter.exe]"""
import collections, glob, os, re, struct, subprocess, sys, zlib
from concurrent.futures import ProcessPoolExecutor

TESTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
sys.path.insert(0, TESTS)
import bnd2
from carfile import load, problems

KINDS, RIMS, MODEL = 0x80000000, 2, 0x51
OWN = {1085698, 1085830, 589261, 392074, 1160025, 122701, 2196529, 122757, 435169, 535435, 393276, 2076524}   # the cars we take rims from


def crc(r):
    return zlib.crc32(b"".join(r.block(k) or b"-" for k in range(4)))


def look(job):
    """compares a car file to the game's: what's wrong, its resources, and how much more memory it needs"""
    game, path, car, number, extra, textures = job
    new, old = bnd2.Bundle(path), bnd2.Bundle(os.path.join(game, "VEHICLES", os.path.basename(path)))
    bad = problems(path, textures, extra)
    was, now = {r.id: r for r in old.resources}, {r.id: r for r in new.resources}
    file, lo = int(re.search(r"VEH_(\d+)_", path)[1]), "_LO" in path
    spec = (0x01020001 if lo else 0x01010001) << 32 | file
    twice = lambda b: {k for k, n in collections.Counter((r.id, r.stream) for r in b.resources).items() if n > 1}
    streams = lambda b: collections.Counter(r.id for r in b.resources)   # the game's files have some resources once per
                                                                         # stream
    if twice(new) or any(n > max(streams(old)[i], 1) for i, n in streams(new).items()):
        bad.append("a resource twice")
    if (new.resources[0].stream, [r.stream for r in new.resources]) != (0, sorted(r.stream for r in new.resources)):
        bad.append("streams not together")
    gone = set(was) - set(now)
    own = [r for r in new.resources if r.type == MODEL and struct.unpack_from("<H", r.block(0), 0x1A)[0] == number * 32]
    if any(was[i].type != MODEL for i in gone) or len(gone) != len({r.id for r in own}) or {r.id for r in own} & set(was):
        bad.append("%d resources gone, %d rims of its own" % (len(gone), len(own)))
    if extra and not own:
        bad.append("no rims of its own")
    for i in set(was) & set(now):
        if crc(was[i]) != crc(now[i]) and i != spec and not {k for k, *_ in was[i].imports()} & gone:
            bad.append("%x changed" % i)
    if struct.unpack_from("<I", now[spec].block(0), 0x28)[0] != car or 0 in now[spec].block(0)[0x2C:0x30]:
        bad.append("not marked for tuning")
    # only the first one in the car streams goes into the car pool
    need = lambda b: [sum((r.sizes[k] & 0xFFFFFFF) for r in b.resources if r.stream == 0) for k in range(4)] + [sum(r.stream == 0 for r in b.resources)]
    return os.path.basename(path), bad, {r.id: crc(r) for r in new.resources if r.id not in was or r.id == spec}, need(old), need(new)


def lists(path):
    """the menu's lists: group -> number of packs"""
    r = [r for r in bnd2.Bundle(path).resources if r.id == 0x010000000017D1C0][0].block(0)
    u = lambda o: struct.unpack_from("<I", r, o)[0]
    return {u(u(u(16) + 4 * k) + 12): r[u(u(16) + 4 * k) + 20] for k in range(struct.unpack_from("<H", r, 20)[0])}


def main():
    game, work = sys.argv[1:3]
    exe = sys.argv[3] if len(sys.argv) > 3 else os.path.join(TESTS, r"..\build\NFS13AddonCars.exe")
    addons, out = os.path.join(work, "addons"), os.path.join(work, "out")
    assert not os.path.exists(addons), "the work folder is not empty"
    os.makedirs(addons)
    run = lambda: subprocess.run([exe, "--game", game, "--addons", addons, "--out", out, "--stock-cars"], capture_output=True, encoding="utf8").stdout
    log = run()
    bad = [line for line in log.splitlines() if "only change its paint" in line or "no other rims" in line or "won't do anything" in line]
    if "nothing changed" not in run():
        bad.append("it is done again at the next start")
    manifest = open(os.path.join(addons, "_cache", "manifest_out.ini"), encoding="utf8").read()
    section = lambda name: dict(re.findall(r"(\d+) = (\d+)", manifest.split("[%s]" % name)[1].split("[")[0]))
    stock, numbers = {int(c) for c in section("Stock")}, {int(g): int(n) for g, n in section("Parts").items()}
    groups, before = lists(out + r"\GAMELOGIC\GAMEPLAY.BNDL"), lists(game + r"\GAMELOGIC\GAMEPLAY.BNDL")
    options = {car: 13 - (car in OWN) for car in stock}
    for car in stock:
        if groups.get(KINDS | RIMS + 1 << 24 | car) != options[car]:
            bad.append("car %d: %s rims in the menu, not %d" % (car, groups.get(KINDS | RIMS + 1 << 24 | car), options[car]))
    if any(groups.get(g) != n for g, n in before.items()) or set(numbers) != {KINDS | RIMS + 1 << 24 | c for c in stock}:
        bad.append("the menu's lists")
    if len(set(numbers.values())) != len(stock) or max(numbers.values()) > 2047:
        bad.append("numbers %s" % sorted(numbers.values()))
    entries = lambda p: [r for r in bnd2.Bundle(p).resources][0].block(0)
    if entries(out + r"\VEHICLES\VEHICLELIST.BNDL") != entries(game + r"\VEHICLES\VEHICLELIST.BNDL"):
        bad.append("the car list changed")
    textures = dict.fromkeys(load(out + r"\VEHICLES\VEHICLETEX.BNDL"))
    jobs = []
    for p in glob.glob(out + r"\VEHICLES\VEH_*.BNDL"):
        spec = [r for r in bnd2.Bundle(p).resources if r.id & 0xFFFFFFFF == int(re.search(r"VEH_(\d+)_", p)[1]) and r.id >> 32 in (0x01010001, 0x01020001)]
        car = struct.unpack_from("<I", spec[0].block(0), 0x28)[0]
        jobs.append((game, p, car, numbers.get(KINDS | RIMS + 1 << 24 | car, 0), options.get(car, 0) - 1, textures))
    seen, taken, grown = {}, set(), collections.defaultdict(list)
    with ProcessPoolExecutor(6) as pool:
        for name, wrong, new, was, now in pool.map(look, jobs):
            bad += [name + ": " + w for w in wrong[:4]]
            for i, c in new.items():
                if seen.setdefault(i, c) != c:
                    bad.append("%s: %x is something else in another file" % (name, i))
            grown[name[-7:-5]].append((now[4] - was[4], now[0] - was[0], now[4], now[0], sum(now[1:4]) - sum(was[1:4])))
        for ids in pool.map(table, [p for p in glob.glob(game + r"\**\*.BNDL", recursive=True) if "_generated" not in p and "\\addons\\" not in p]):
            taken |= ids
    if {i for i in seen if i >> 32 not in (0x01010001, 0x01020001)} & taken:
        bad.append("numbers the game uses: %s" % [hex(i) for i in sorted(set(seen) & taken)[:4]])
    for kind, g in sorted(grown.items()):
        print("%s: up to %d more resources (%d in all), %d KB more main (%d KB in all), %d KB more graphics memory while it loads"
              % (kind, max(x[0] for x in g), max(x[2] for x in g), max(x[1] for x in g) >> 10, max(x[3] for x in g) >> 10, max(x[4] for x in g) >> 10))
    print("%d cars, %d files" % (len(stock), len(jobs)))
    print("\n".join(["FAIL " + b for b in bad[:20]]) or "ok")
    sys.exit(bool(bad))


def table(path):
    """the resources in a bundle"""
    d = open(path, "rb").read(0x70)
    if d[:4] != b"bnd2":
        return set()
    count, at = struct.unpack_from("<2I", d, 12)
    with open(path, "rb") as f:
        f.seek(at)
        d = f.read(count * 0x48)
    return {struct.unpack_from("<Q", d, 0x48 * k)[0] for k in range(count)}


if __name__ == "__main__":
    main()
