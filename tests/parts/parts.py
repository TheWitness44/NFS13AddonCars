"""Gives a car every kind of body part, then checks the marks on the models, the menu's lists and the pages that lead to them.
usage: python -X utf8 parts.py <game folder> <folder with addon cars to borrow files from> <empty work folder> [converter.exe]"""
import json, os, re, shutil, struct, subprocess, sys, zlib
from concurrent.futures import ThreadPoolExecutor

G, A, W = sys.argv[1:4]
EXE = sys.argv[4] if len(sys.argv) > 4 else os.path.join(os.path.dirname(os.path.abspath(__file__)), r"..\..\build\NFS13AddonCars.exe")
FIRST = ["Spoilers", "Hoods", "Rims"]       # same order as the plugin. Rims come from other cars
BODY = ["Front Bumpers", "Rear Bumpers", "Skirts", "Roofs", "Roof Scoops", "Trunks", "Mirrors", "Exhausts"]
KINDS = FIRST + BODY
FIRST_PAGE, BODY_PAGE, TUNE_PAGE, SCULPT_PAGE = 9100022, 9100042, 9100043, 9100041
OURS, ONLINE, ONLINE_MENU, ONLINE_FIRST = 9100021, 9100047, 0x160E86, 0x19A158   # states with the pages in them, and the game's
SCREENS = 371621, 371720, 371725, 1019407, 1019814     # free roam, then online
MODEL, MARK = 0x51, 0x1A
assert not os.path.exists(os.path.join(W, "all")), "the work folder is not empty"


def load(path):
    """id -> (type, first block, [(imported id, offset)])"""
    d = open(path, "rb").read()
    count, entries, *blocks = struct.unpack_from("<6I", d, 12)
    zipped = struct.unpack_from("<I", d, 0x24)[0] & 1
    out = {}
    for e in range(count):
        o = entries + e * 0x48
        rid, = struct.unpack_from("<Q", d, o)
        disk, at = struct.unpack_from("<4I", d, o + 0x18), struct.unpack_from("<4I", d, o + 0x28)
        imports, kind = struct.unpack_from("<2I", d, o + 0x38)
        n, = struct.unpack_from("<H", d, o + 0x40)
        b = d[blocks[0] + at[0]:blocks[0] + at[0] + disk[0]]
        b = zlib.decompress(b) if zipped and disk[0] else b
        out[rid] = kind, b, [struct.unpack_from("<QI", b, imports + 16 * i) for i in range(n)]
    return out


def body_models(path):
    """the numbers of a car file's models, without the wheels"""
    number, res = int(re.search(r"VEH_(\d+)_", path)[1]), load(path)
    _, spec, imports = res[(0x01020001 if "_LO" in path else 0x01010001) << 32 | number]
    named = {o & 0x7FFFFFFF: rid for rid, o in imports}
    wheels, = struct.unpack_from("<I", spec, 12)
    taken = set()
    for w in range(spec[0x13]):
        models, _, n = struct.unpack_from("<IIH", spec, wheels + 0x90 * w + 0x78)
        taken |= {named.get(models + 4 * k) for k in range(n)}
    return sorted(r & 0xFFFFFFFF for r, v in res.items() if v[0] == MODEL and r not in taken)


def borrowed():
    """the car with the most body models"""
    best = None
    for car in sorted(os.listdir(A)):
        files = [f for f in os.listdir(os.path.join(A, car)) if re.fullmatch(r"VEH_\d+_HI\.BNDL", f)] if not car.startswith("_") and os.path.isdir(os.path.join(A, car)) else []
        if len(files) == 1:
            hi = os.path.join(A, car, files[0])
            models = [body_models(hi), body_models(hi.replace("_HI", "_LO"))]
            if best is None or min(map(len, models)) > min(map(len, best[1])):
                best = hi, models
    return best


HI, (IN_HI, IN_LO) = borrowed()
print("borrowing", os.path.basename(os.path.dirname(HI)), len(IN_HI), "and", len(IN_LO), "body models")
hexed = lambda m: "%02X_%02X_%02X_%02X" % tuple(m.to_bytes(4, "little"))


def name12(v):
    """the state machine's names: 12 letters in a number"""
    s = ""
    for _ in range(12):
        s, v = " -/0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ_"[v % 40] + s, v // 40
    return s.strip()


def pages(out, inside):
    """state -> {name of the way out: the state it leads to, None for leaving}, for the states inside one"""
    b = load(out + r"\GAMELOGIC\GAMEMODES.BNDL")[0x01000000000EF1E8][1]
    at, n = struct.unpack_from("<2I", b, 12)
    records = {struct.unpack_from("<I", b, at + 32 * k + 4)[0]: at + 32 * k for k in range(n)}
    root = records[inside]
    ways, = struct.unpack_from("<I", b, root + 12)
    found = {}
    for i in range(b[root + 31]):
        state, to, count, _ = struct.unpack_from("<4I", b, ways + 16 * i)
        assert state in records, "state %d has no record" % state
        found[state] = {}
        for j in range(count):
            kind, target = b[to + 24 * j + 16], struct.unpack_from("<I", b, to + 24 * j + 20)[0]
            found[state][name12(struct.unpack_from("<Q", b, to + 24 * j + 8)[0])] = struct.unpack_from("<I", b, target + 8)[0] if kind == 1 else None
    return found


def check_pictures(out, screen):
    """the widget that loads the lists' pictures asks the plugin for them, in both of its forms"""
    f = load(out + r"\UI\SCREENS2\%d.BNDL" % screen)
    data, text = f[0x0100000000000000 | screen][1], f[zlib.crc32(b"availablepaints_1679550.json")][1]
    for name in (b"Rollouts.ListPictures", b"Rollouts.NumListPictures"):
        assert name + b"\0" in data and b'"%s"' % name in text, "the lists won't have pictures"


def links(out, screen):
    """the names each page of links asks for, and the groups the screen has"""
    f = load(out + r"\UI\SCREENS2\%d.BNDL" % screen)
    b = f[0x0100000000000000 | screen][1]
    groups, n = struct.unpack_from("<2I", b, 0x1C)
    found, every = {}, set()
    for k in range(n):
        g, = struct.unpack_from("<I", b, groups + 4 * k)
        number, = struct.unpack_from("<I", b, g + 0x14)
        widgets, = struct.unpack_from("<I", b, g + 0x1C)
        every.add(number)
        if number not in (9100001, 1679696, 9100121, 9100131):
            continue
        for j in range(b[g + 0x21]):
            w, = struct.unpack_from("<I", b, widgets + 4 * j)
            text, size = struct.unpack_from("<2I", b, w + 12)
            key = "%s_%d.json" % (b[w + 12 + text:w + 11 + text + size].decode(), struct.unpack_from("<I", b, w + 0x18)[0])
            raw = f[zlib.crc32(key.lower().encode())][1]
            page = json.loads(raw[raw.find(b"{"):raw.rfind(b"}") + 1])
            assert len(page.get("Sources") or []) <= 8 and len(page.get("Adapters") or []) <= 20, "too much for the game's page"
            if page.get("Entries"):
                found[number] = [e["Token"] for e in page["Entries"]]
                at, count = struct.unpack_from("<2I", b, w + 0x44)
                strings = [struct.unpack_from("<2I", b, at + 32 * i + 12) for i in range(count)]
                assert [b[at + 32 * i + 12 + o:at + 32 * i + 11 + o + size].decode() for i, (o, size) in enumerate(strings)] == found[number], "a page's two forms differ"
            elif number == 1679696:   # all the links have to be in one of its items
                items = [a["BindingSplices"][0] for a in page["Adapters"] if a["Name"].endswith("Item") and not a["Name"].startswith("Has")]
                shown = [i for s in items for i in range(s.get("offset", 0), int(s["dataSources"][0]["length"]))]
    assert screen == SCREENS[0] or shown == list(range(len(found[1679696]))), "links without an item"
    return found, every


def choices(out):
    """group of packs -> how many packs"""
    b = load(out + r"\GAMELOGIC\GAMEPLAY.BNDL")[0x010000000017D1C0][1]
    at, = struct.unpack_from("<I", b, 0x10)
    n, = struct.unpack_from("<H", b, 0x14)
    return {struct.unpack_from("<I", b, g + 12)[0]: b[g + 0x14] for g in struct.unpack_from("<%dI" % n, b, at)}


def case(name, parts, *flags):
    """parts: {kind: [the models of each option, as (HI's, LO's)]}"""
    work = os.path.join(W, name)
    car = os.path.join(work, "addons", "Test")
    os.makedirs(car)
    for f in (HI, HI.replace("_HI", "_LO")):
        shutil.copy(f, car)
    with open(os.path.join(car, "addon.ini"), "w") as f:
        for kind, options in parts.items():
            f.write("[%s]\n" % kind + "".join("OPTION %d = %s\n" % (k, ", ".join(hexed(m) for m in o)) for k, o in enumerate(options)))
    out = os.path.join(work, "out")
    log = subprocess.run([EXE, "--game", G, "--addons", os.path.join(work, "addons"), "--out", out, *flags], capture_output=True, encoding="utf8").stdout
    if "1 addon car(s) ready" not in log:
        return name, ["the car isn't ready"], log
    bad = []
    manifest = open(os.path.join(work, r"addons\_cache\manifest_out.ini"), encoding="utf8").read()
    vid, = map(int, re.findall(r"(?m)^(\d+) = Test", manifest.split("[Cars]")[1]))
    numbers = {int(a): int(b) for a, b in re.findall(r"(?m)^(\d+) = (\d+)$", manifest.partition("[Parts]")[2])}
    groups = choices(out)
    shown = {k: o for k, o in parts.items() if len(o) > 1}
    for kind, name_ in enumerate(KINDS):
        group = 0x80000000 | (kind + 1) << 24 | vid
        if name_ == "Rims":
            continue
        if groups.get(group, 0) != len(shown.get(name_, ())) or (group in numbers) != (name_ in shown):
            bad.append("%s: %d in the menu" % (name_, groups.get(group, 0)))
    if len(set(numbers.values())) != len(numbers):
        bad.append("two lists share a number")
    want = {m: numbers.get(0x80000000 | (KINDS.index(k) + 1) << 24 | vid, 0) * 32 + n for k, o in shown.items() for n, ms in enumerate(o) for m in ms}
    for kind in ("HI", "LO"):
        res = load(os.path.join(out, "VEHICLES", "VEH_%d_%s.BNDL" % (vid, kind)))
        # a model can get a new number, but the file keeps its order (rims get added at the end)
        before = [r & 0xFFFFFFFF for r, v in load(HI.replace("_HI", "_" + kind)).items() if v[0] == MODEL]
        marks = dict(zip(before, [struct.unpack_from("<H", v[1], MARK)[0] for v in res.values() if v[0] == MODEL]))
        for m in (IN_HI if kind == "HI" else IN_LO):
            if marks[m] != want.get(m, 0):
                bad.append("%s %s marked %d, not %d" % (kind, hexed(m), marks[m], want.get(m, 0)))
    # every link has to lead to a page, every page back to where you opened it, and Autosculpt back to all of them
    for screen in SCREENS:
        check_pictures(out, screen)
        online = screen != SCREENS[0]
        bad += check_ways(pages(out, ONLINE if online else OURS), *links(out, screen), *((ONLINE_FIRST, "TO_ROLLOUT", 1679696) if online else (FIRST_PAGE, "TO_CUST", 9100001)))
    menu = pages(out, ONLINE_MENU)
    if ONLINE_FIRST in menu or menu[ONLINE]["TO_MODS"] not in menu or menu[0x160E88]["TO_ROLLOUT"] != ONLINE or len(menu) > 31:
        bad.append("the online menu doesn't lead to the pages")
    return name, bad, log


def check_ways(ways, asked, groups, first_page, home, first_group):
    """what's wrong with the way from page to page"""
    bad = []
    first, body, tuning = asked[first_group], asked[9100121], asked[9100131]
    missing = {9100121, 9100131, 9100011, 9100111, 9100141, 9100151, 9100161} - groups
    if missing:
        bad.append("no page for %s" % missing)
    if len(body) != len(BODY):
        bad.append("the BODY PARTS page has %d links" % len(body))
    for token, page in (("TO_BODY", BODY_PAGE), ("TO_TUNE", TUNE_PAGE)):
        if ways[first_page].get(token) != page or ways[page].get(home) != first_page:
            bad.append("the way of %s" % token)
    if sorted(tuning) != ["TO_NOTE", "TO_SOUND", "TO_STANCE"]:
        bad.append("the TUNING page has %s" % tuning)
    for page, back, tokens in ((first_page, home, first), (BODY_PAGE, "TO_BODY", body), (TUNE_PAGE, "TO_TUNE", tuning)):
        for t in tokens:
            if t in ("TO_MODS", "TO_REVENGE", "TO_PAINT") and home == "TO_ROLLOUT":   # the game's, outside of ours
                if ways[page].get(t, 0) is not None:
                    bad.append("%s doesn't leave" % t)
                continue
            to = ways[page].get(t)
            if to is None or to not in ways:
                bad.append("%s leads nowhere" % t)
            elif t not in ("TO_MOD", "TO_PAINT", "TO_BODY", "TO_TUNE"):
                sculpts = page == TUNE_PAGE or (ways[to].get("TO_SCULPT") == SCULPT_PAGE and ways[SCULPT_PAGE].get(t) == to)
                if ways[to].get(back) != page or not sculpts:
                    bad.append("%s doesn't lead back" % t)
    return bad


pairs = list(zip(IN_HI, IN_LO))
kinds = [k for k in KINDS if k != "Rims"]
assert len(pairs) >= len(kinds) + 1, "no car has enough models"
every = {k: [(), pairs[n]] for n, k in enumerate(kinds)}
CASES = [
    ("all", every),
    ("body parts only", {k: every[k] for k in BODY}, "--no-game-rims"),
    ("one kind", {"Roof Scoops": [(), pairs[0], pairs[1]]}, "--no-game-rims"),
    ("nothing to choose", {"Trunks": [pairs[0]]}, "--no-game-rims"),
    ("none", {}, "--no-game-rims"),
]
wrong = 0
with ThreadPoolExecutor(3) as pool:
    for name, bad, log in pool.map(lambda c: case(*c), CASES):
        wrong += bool(bad)
        print("FAIL" if bad else "ok  ", name, *bad[:4], sep="  ")
        for line in log.splitlines():
            if "Customize Car:" in line or "no model" in line:
                print("      " + line.strip())
sys.exit(wrong != 0)
