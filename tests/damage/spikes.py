"""Crashes a car in every zone, one 5 % step at a time, and lists the edges of its mesh that stretch.
spikes.py <car.BNDL>..."""
import collections
import concurrent.futures
import os
import sys

import numpy as np

from carmesh import meshes
from crash import ZONES, Crash, skin

LONGER, TIMES = 0.06, 1.8      # it's a spike if an edge gets this many meters and times longer


def edges(tri):
    e = np.sort(np.concatenate([tri[:, [0, 1]], tri[:, [1, 2]], tri[:, [2, 0]]]), 1)
    return np.unique(e, axis=0)


def stretch(mesh, pose, e):
    now = skin(mesh, pose)
    a = np.linalg.norm(mesh["pos"][e[:, 0]] - mesh["pos"][e[:, 1]], axis=1)
    b = np.linalg.norm(now[e[:, 0]] - now[e[:, 1]], axis=1)
    return a, b


def measure(path):
    car = Crash(path)
    lods = [(r, meshes(r)) for r in car.bundle.resources if r.type == 5]
    lods = [(r, [m for m in ms if m["skinned"]]) for r, ms in lods]
    lods = [(r, ms) for r, ms in lods if ms]
    out = {}
    for r, ms in lods:
        es = [edges(m["tri"]) for m in ms]
        for z in ZONES:
            count, length, who = 0, 0.0, collections.Counter()
            for step in range(1, 21):
                pose = car.pose({z: step / 20})
                n, l = 0, 0.0
                for m, e in zip(ms, es):
                    a, b = stretch(m, pose, e)
                    bad = (b > a + LONGER) & (b > a * TIMES)
                    n += int(bad.sum())
                    l = max(l, float((b - a)[bad].max()) if bad.any() else 0.0)
                    for i in np.nonzero(bad)[0]:
                        top = tuple(sorted({int(m["bones"][v][np.argmax(m["w"][v])]) for v in e[i]}))
                        who[top] += 1
                count, length = max(count, n), max(length, l)
            out[r.id & 0xFFFFFFFF, z] = (count, length, who)
    return car, lods, out


def report(p):
    car, lods, out = measure(p)
    lines = [p[-70:]]
    for r, ms in lods:
        of = {z: out[r.id & 0xFFFFFFFF, z] for z in ZONES}
        row = ["%s %d (%.0f cm)" % (z, n, 100 * l) for z, (n, l, _) in of.items() if n]
        who = sum((w for _, _, w in of.values()), collections.Counter())
        if row or "-a" in sys.argv:
            lines.append("  %08x %6d points: %s   bones %s" % (r.id & 0xFFFFFFFF, sum(len(m["pos"]) for m in ms), ", ".join(row) or "none",
                                                              who.most_common(6)))
    return "\n".join(lines)


if __name__ == "__main__":
    with concurrent.futures.ProcessPoolExecutor(8) as pool:
        for text in pool.map(report, [a for a in sys.argv[1:] if a != "-a"]):
            print(text)
