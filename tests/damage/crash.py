"""Works out what a crash does to a car's mesh, the same way the game does (0x5B62F0, 0x9F3250, 0x5B1680, 0x9F4560).

A car bundle has one crash clip per damage zone (type 0xB0), in the order of ZONES. Each has 21 keys, one for every 5 % of
damage. A key moves and turns bones in the car's skeleton (type 0xB2) and sets their size to 1 or 0. A piece that comes off
is a bone that shrinks down to nothing (and gets moved away). Anything that's only partly on that bone gets dragged along, so
vertices it shares with a bone that stays are the spikes you see in a crash.
On top of that, the joints (VehicleDamageBehaviour, "Bodyparts") swing a bone within limits that grow with the damage of
their zone."""
import math
import os
import struct
import sys
import zlib

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from bnd2 import Bundle  # noqa: E402

ZONES = ("front", "rear", "left", "right", "front left", "front right", "rear left", "rear right")
HI = 0x01000000 << 32
BEHAVIOUR = HI | 0x002AA2        # the layout of a VehicleDamageBehaviour, its first import


def quat(bits):
    """a 32-bit rotation: which of x y z w got dropped (the biggest one), then the other three, 10 bits each"""
    big = bits >> 30
    rest = [(((bits >> (20 - 10 * k)) & 0x3FF) / 1023 * 2 - 1) / math.sqrt(2) for k in range(3)]
    rest.insert(big, math.sqrt(max(0.0, 1 - sum(c * c for c in rest))))
    q = np.array(rest)
    return q if q[3] >= 0 else -q


IDENTITY = quat(0xDFF7FDFF)


def mul(a, b):
    """turn by b, then by a"""
    return np.append(a[3] * b[:3] + b[3] * a[:3] + np.cross(a[:3], b[:3]), a[3] * b[3] - a[:3] @ b[:3])


def matrix(q):
    x, y, z, w = q / np.linalg.norm(q)
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


class Crash:
    def __init__(self, path):
        self.bundle = Bundle(path)
        res = {r.id: r for r in self.bundle.resources}
        self._skeleton(next(r for r in self.bundle.resources if r.type == 0xB2 and struct.unpack_from("<H", r.block(0), 2)[0] > 8).block(0))
        joints = next(r for r in self.bundle.resources if r.type == 0x15 and any(i == BEHAVIOUR and not o & 0xFFFF for i, o, _ in r.imports()))
        self._clips(res[next(i for i, o, _ in joints.imports() if o & 0xFFFF == 0x1C)].block(0))
        self._joints(joints.block(0))

    def _skeleton(self, d):
        n, bones, _, names = struct.unpack_from("<2xH3I", d)
        rows = [struct.unpack_from("<3f4x4f4i", d, bones + 0x30 * k) for k in range(n)]
        self.rest = np.array([r[:3] for r in rows])
        self.parent = [r[7] for r in rows]
        self.names = list(struct.unpack_from("<%dI" % n, d, names))

    def _clips(self, d):
        count, table = struct.unpack_from("<2xH4xI", d)
        self.clips = []
        for t in struct.unpack_from("<%dI" % count, d, table):
            keys, bones, turns, moves, sizes = struct.unpack_from("<5I", d, t + 4)
            o = struct.unpack_from("<9I", d, t + 0x38)
            base = struct.unpack_from("<H", d, t + 0x36)[0]
            maps = [d[t + o[k]:t + o[k] + bones] for k in (4, 7, 6)]
            move = np.frombuffer(d, "<f4", keys * moves * 4, t + o[1]).reshape(keys, moves, 4)
            turn = np.frombuffer(d, "<u4", keys * turns, t + o[5]).reshape(keys, turns)
            size = np.frombuffer(d, "<f4", keys * sizes, t + o[8]).reshape(keys, sizes)
            self.clips.append(dict(keys=keys, base=base,
                                   move={k: move[:, m, :3] - move[0, m, :3] for k, m in enumerate(maps[0]) if m != 255},
                                   turn={k: turn[:, m] for k, m in enumerate(maps[1]) if m != 255},
                                   size={k: size[:, m] for k, m in enumerate(maps[2]) if m != 255}))

    def _joints(self, d):
        at, = struct.unpack_from("<I", d, 0x24)
        self.joints = []
        for k in range(struct.unpack_from("<H", d, 0x30)[0]):
            a = at + 192 * k
            f = lambda o, n: struct.unpack_from("<%df" % n, d, a + o)  # noqa: E731
            s, n = struct.unpack_from("<2I", d, a + 0x90)
            name = d[a + 0x90 + s:a + 0x90 + s + n].split(b"\0")[0].decode("latin1")
            zone, steps = struct.unpack_from("<2H", d, a + 0xB0)
            key = zlib.crc32(name.encode()) ^ 0xFFFFFFFF
            first, = struct.unpack_from("<I", d, a + 0xAC)
            self.joints.append(dict(name=name, at=a, bone=self.names.index(key) if key in self.names else None, limits=(f(0x10, 2), f(0x20, 2), f(0x30, 2)), centre=f(0x40, 3), zone=zone,
                                    steps=[struct.unpack_from("<2f", d, first + 24 * j + 0x10) for j in range(steps)]))

    def gone(self):
        """bone -> (zone, damage) it comes off at"""
        out = {}
        for z, c in zip(ZONES, self.clips):
            for b, s in c["size"].items():
                if (s < 0.5).any():
                    out[b] = (z, int(np.argmax(s < 0.5)) * 5)
        return out

    def looseness(self, joint, damage):
        """how far a joint can swing at its zone's damage, as 0..1 of its limits (0x5B1680)"""
        d = damage.get(ZONES[joint["zone"] - 1], 0.0)
        steps = joint["steps"]
        return float(np.interp(d, [s[0] for s in steps], [s[1] for s in steps])) if steps else d

    def pose(self, damage, swing=None):
        """damage: {zone: 0..1}, swing: {joint: (pitch, yaw, roll), each -1..1 of the limits the damage allows}
        -> for every bone (3x3, offset): where a vertex on that bone goes"""
        n = len(self.rest)
        move, size, turn = np.zeros((n, 3)), np.ones(n), [np.array([0.0, 0, 0, 1])] * n
        for z, c in zip(ZONES, self.clips):
            key = int(round(min(1.0, damage.get(z, 0.0)) * (c["keys"] - 1) - 0.499))
            if damage.get(z, 0.0) <= 0:
                continue
            for b, m in c["move"].items():
                move[b] += m[key]
            for b, t in c["turn"].items():
                turn[b] = mul(turn[b], mul(quat(int(t[key])), quat(int(t[0])) * (-1, -1, -1, 1)))
            for b, s in c["size"].items():
                size[b] = s[key]
        for j in self.joints:
            part = (swing or {}).get(j["name"])
            if part and j["bone"] is not None:
                loose = self.looseness(j, damage)
                v = np.radians([loose * abs(lim[0] if x < 0 else lim[1]) * x for x, lim in zip(part, j["limits"])])
                angle = np.linalg.norm(v)
                if angle > 1e-6:
                    turn[j["bone"]] = mul(turn[j["bone"]], np.append(v / angle * math.sin(angle / 2), math.cos(angle / 2)))
        world = [None] * n
        for b in range(n):     # parents come first
            p = self.parent[b]
            if p < 0:
                world[b] = (matrix(turn[b]), self.rest[b] + move[b], size[b])
            else:
                r, o, s = world[p]
                world[b] = (r @ matrix(turn[b]), o + s * (r @ (self.rest[b] - self.rest[p] + move[b])), s * size[b])
        return [(r * s, o - (r * s) @ self.rest[b]) for b, (r, o, s) in enumerate(world)]


def skin(mesh, pose):
    r, o = np.array([p[0] for p in pose]), np.array([p[1] for p in pose])
    b = np.where(mesh["w"] > 0, mesh["bones"], 0)
    return np.einsum("vk,vkij,vj->vi", mesh["w"], r[b], mesh["pos"]) + np.einsum("vk,vki->vi", mesh["w"], o[b])
