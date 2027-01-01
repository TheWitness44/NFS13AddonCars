"""Shared code for the tests that look at car files."""
import collections, re, struct, zlib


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


def problems(path, textures, others):
    """what's wrong with a car file whose wheels should have this many rims besides the stock ones"""
    number = int(re.search(r"VEH_(\d+)_", path)[1])
    res = load(path)
    _, spec, imports = res[(0x01020001 if "_LO" in path else 0x01010001) << 32 | number]
    named = {o & 0x7FFFFFFF: rid for rid, o in imports}
    wheels, = struct.unpack_from("<I", spec, 12)
    bad = []
    for w in range(spec[0x13]):
        models, turns = struct.unpack_from("<II", spec, wheels + 0x90 * w + 0x78)
        n, = struct.unpack_from("<H", spec, wheels + 0x90 * w + 0x80)
        marks = collections.defaultdict(list)
        for k in range(n):
            if struct.unpack_from("<I", spec, models + 4 * k)[0]:
                bad.append("a list place that isn't empty")
            if models + 4 * k in named:
                rid = named[models + 4 * k]
                if rid not in res:
                    bad.append("a model that isn't there")
                else:
                    marks[struct.unpack_from("<H", res[rid][1], 0x1A)[0]].append(turns >> (k % 32) & 1)
        if n > 255:
            bad.append("too many models")
        options = sorted(m for m in marks if m)
        if [m % 32 for m in options] != (list(range(others + 1)) if others else []) or len({m // 32 for m in options}) > 1:
            bad.append("options %s" % options)
        if any(0 in marks[m] for m in options):
            bad.append("rims that don't turn")
    # whatever the rims use has to be in the car's file or the shared one
    for rid, (kind, _, imports) in res.items():
        bad += ["%x uses %x, which is nowhere" % (rid, i) for i, _ in imports
                if 0x00F50000 <= i & 0xFFFFFFFF < 0x01000000 and i not in res and i not in textures]
    return bad
