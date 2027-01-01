"""Reads a car bundle's skinned meshes (type 5) straight from the file: positions (meters, in the game's axes: x left,
y up, z forward), bones, weights and triangles."""
import os, struct, sys
import numpy as np
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from bnd2 import Bundle


def weights(raw):
    """the bones and weights (4 bytes each, next to each other) of a mesh's vertices, wherever its layout has them. None if
    it doesn't have any"""
    for at in range(8, raw.shape[1] - 7, 4):
        bones, w = raw[:, at:at + 4].astype(int), raw[:, at + 4:at + 8].astype(float)
        if np.all(np.abs(w.sum(1) - 255) <= 3) and bones[w > 0].max() < 64:
            return bones, w / 255
    return None, None


def meshes(r):
    h, d = r.block(0), r.block(1)
    n, at = struct.unpack_from("<HI", h, 0x12)
    imp = {o & 0x7FFFFFFF: i for i, o, _ in r.imports()}
    out = []
    for k in range(n):
        m, = struct.unpack_from("<I", h, at + 4 * k)
        io, ib, iz = struct.unpack_from("<3I", h, m + 0x3C)
        vo, vb = struct.unpack_from("<2I", h, m + 0x54)
        used, = struct.unpack_from("<I", h, m + 0x1C)      # both buffers are zero padded to 16 bytes
        idx = np.frombuffer(d, "<u%d" % iz, used, io).astype(np.int64)
        end = 0xFFFF if iz == 2 else 0xFFFFFFFF
        count = int(idx[idx != end].max()) + 1
        stride = vb // count & ~3
        raw = np.frombuffer(d, np.uint8, count * stride, vo).reshape(count, stride)
        pos = raw[:, :6].copy().view("<i2").astype(float) / 32767 * 10
        bones, w = weights(raw)
        a, b, c = idx[:-2], idx[1:-1], idx[2:]
        ok = (a != end) & (b != end) & (c != end) & (a != b) & (b != c) & (a != c)
        ends = np.maximum.accumulate(np.where(idx == end, np.arange(len(idx)), -1))[:-2]
        back = (np.arange(len(a)) - ends) % 2 == 0           # every other triangle in a strip is wound backwards
        tri = np.where(back[:, None], np.stack([b, a, c], 1), np.stack([a, b, c], 1))[ok]
        out.append(dict(material=imp.get(m + 0x20, 0), stride=stride, pos=pos, bones=bones, w=w, tri=tri, skinned=w is not None))
    return out
