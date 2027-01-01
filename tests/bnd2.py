"""Minimal reader/writer for NFS Most Wanted (2012) PC bundles (BND2 version 5).

Layout learned from the files themselves:
  header 0x70 bytes: 'bnd2', u16 version 5, u16 platform 1, u32 debug data offset (the file
  size when there is none), u32 resource count, u32 entry table offset (0x70), u32 block
  offsets[4] (an empty block points at the end of the file), u32 flags (1 = zlib),
  u32 main resource id, zero padding.
  entry 0x48 bytes: u64 id, u32 size | alignment << 28 [4], u32 disk size[4],
  u32 offset in block[4], u32 import offset, u32 type, u16 import count, u8 flags, u8 stream,
  u32 padding.
  imports: 16-byte records {u64 id, u32 patch offset, u32 0} at import offset in block 0.
  Blocks follow the table back to back; resources follow each other inside a block.
"""
import struct
import zlib

ENTRY = 0x48


class Resource:
    def __init__(self, rid, rtype, sizes, imp_off, imp_count, rflags, stream, raw, tail, zipped):
        self.id = rid
        self.type = rtype
        self.sizes = list(sizes)
        self.imp_off = imp_off
        self.imp_count = imp_count
        self.flags = rflags
        self.stream = stream
        self.raw = raw                  # on-disk bytes per block, reused when a block is untouched
        self.tail = tail
        self._zipped = zipped
        self._blocks = [None] * 4
        self._dirty = [False] * 4

    def block(self, b):
        if self.raw[b] is None:
            return None
        if self._blocks[b] is None:
            body = zlib.decompress(self.raw[b]) if self._zipped else self.raw[b]
            if len(body) != self.sizes[b] & 0x0FFFFFFF:
                raise ValueError("size mismatch in resource %x block %d" % (self.id, b))
            self._blocks[b] = body
        return self._blocks[b]

    def set_block(self, b, body):
        self._blocks[b] = bytes(body)
        self._dirty[b] = True

    def disk_bytes(self, b):
        if self.raw[b] is None:
            return None
        if self._dirty[b]:
            return zlib.compress(self._blocks[b], 9) if self._zipped else self._blocks[b]
        return self.raw[b]

    def imports(self):
        b0 = self.block(0)
        return [struct.unpack_from("<QII", b0, self.imp_off + k * 16) for k in range(self.imp_count)]

    def remap_imports(self, mapping):
        if not self.imp_count:
            return 0
        b0 = bytearray(self.block(0))
        changed = 0
        for k in range(self.imp_count):
            pos = self.imp_off + k * 16
            rid = struct.unpack_from("<Q", b0, pos)[0]
            if rid in mapping:
                struct.pack_into("<Q", b0, pos, mapping[rid])
                changed += 1
        if changed:
            self.set_block(0, b0)
        return changed


class Bundle:
    def __init__(self, path):
        data = open(path, "rb").read()
        if data[:4] != b"bnd2" or struct.unpack_from("<H", data, 4)[0] != 5:
            raise ValueError("not a version 5 bundle: " + path)
        self.platform = struct.unpack_from("<H", data, 6)[0]
        dbg_off, count, self.entries_off = struct.unpack_from("<III", data, 0x08)
        block_offs = struct.unpack_from("<4I", data, 0x14)
        self.flags, self.main_id = struct.unpack_from("<II", data, 0x24)
        self.header_pad = data[0x2C:self.entries_off]
        # The game's files have the file size at 0x08, but DGIorio's Blender exporter writes a different offset there.
        # Nothing reads it, and saving always writes the file size.
        self.debug_field = dbg_off
        zipped = bool(self.flags & 1)
        self.resources = []
        for i in range(count):
            e = self.entries_off + i * ENTRY
            rid = struct.unpack_from("<Q", data, e)[0]
            sizes = struct.unpack_from("<4I", data, e + 0x08)
            disk = struct.unpack_from("<4I", data, e + 0x18)
            offs = struct.unpack_from("<4I", data, e + 0x28)
            imp_off, rtype = struct.unpack_from("<II", data, e + 0x38)
            imp_count, rflags, stream = struct.unpack_from("<HBB", data, e + 0x40)
            tail = data[e + 0x44: e + 0x48]
            raw = [data[block_offs[b] + offs[b]: block_offs[b] + offs[b] + disk[b]] if disk[b] else None
                   for b in range(4)]
            self.resources.append(Resource(rid, rtype, sizes, imp_off, imp_count, rflags, stream,
                                           raw, tail, zipped))

    def by_id(self):
        return {r.id: r for r in self.resources}

    def to_bytes(self):
        count = len(self.resources)
        out = bytearray(self.entries_off + count * ENTRY)
        placed = [[None] * 4 for _ in self.resources]
        block_offs = [0] * 4
        for b in range(4):
            block_offs[b] = len(out)
            for i, r in enumerate(self.resources):
                body = r.disk_bytes(b)
                if body is None:
                    continue
                if not (self.flags & 1):
                    align = 1 << (r.sizes[b] >> 28)
                    while (len(out) - block_offs[b]) % align:
                        out.append(0)
                placed[i][b] = (len(out) - block_offs[b], len(body))
                out += body
        size = len(out)
        for b in range(4):
            if not any(p[b] for p in placed):
                block_offs[b] = size
        struct.pack_into("<4sHHIII", out, 0, b"bnd2", 5, self.platform, size, count, self.entries_off)
        struct.pack_into("<4I", out, 0x14, *block_offs)
        struct.pack_into("<II", out, 0x24, self.flags, self.main_id)
        out[0x2C:self.entries_off] = self.header_pad
        for i, r in enumerate(self.resources):
            e = self.entries_off + i * ENTRY
            sizes = []
            for b in range(4):
                if r.raw[b] is None:
                    sizes.append(r.sizes[b])
                elif r._dirty[b]:
                    sizes.append(len(r.block(b)) | (r.sizes[b] & 0xF0000000))
                else:
                    sizes.append(r.sizes[b])
            disk = [placed[i][b][1] if placed[i][b] else 0 for b in range(4)]
            offs = [placed[i][b][0] if placed[i][b] else 0 for b in range(4)]
            struct.pack_into("<Q4I4I4III", out, e, r.id, *sizes, *disk, *offs, r.imp_off, r.type)
            struct.pack_into("<HBB", out, e + 0x40, r.imp_count, r.flags, r.stream)
            out[e + 0x44: e + 0x48] = r.tail
        return bytes(out)

    def save(self, path):
        data = self.to_bytes()
        with open(path, "wb") as f:
            f.write(data)
        return len(data)
