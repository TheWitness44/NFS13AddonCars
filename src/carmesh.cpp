#include "carmesh.hpp"

#include <algorithm>

bool ReadMeshes(const Resource& r, std::vector<Mesh>& out)
{
    const Bytes &head = r.Block(0), &data = r.Block(1);
    if (head.size() < 0x20)
        return false;
    const u32 n = RdU16(head, 0x12), list = RdU32(head, 0x14);
    if (list + 4ull * n > head.size())
        return false;
    for (u32 k = 0; k < n; ++k) {
        const u32 at = RdU32(head, list + 4 * k);
        if (at + 0x60ull > head.size())
            return false;
        Mesh m = {RdU32(head, at + 0x3C), RdU32(head, at + 0x40), RdU32(head, at + 0x44), RdU32(head, at + 0x54),
                  RdU32(head, at + 0x58), 0, 0, RdU32(head, at + 0x1C), at};
        if (static_cast<u64>(m.indices) + m.indexBytes > data.size() || static_cast<u64>(m.vertices) + m.vertexBytes > data.size() ||
            (m.indexSize != 2 && m.indexSize != 4) || static_cast<u64>(m.indexCount) * m.indexSize > m.indexBytes)
            return false;
        for (u32 i = 0; i + m.indexSize <= m.indexBytes; i += m.indexSize) {
            const u32 v = m.indexSize == 2 ? RdU16(data, m.indices + i) : RdU32(data, m.indices + i);
            if (v != (m.indexSize == 2 ? 0xFFFFu : 0xFFFFFFFFu))   // a strip's end
                m.count = std::max(m.count, v + 1);
        }
        if (!m.count)
            return false;
        m.stride = m.vertexBytes / m.count & ~3u;   // the end is padded to 16 bytes
        if (m.stride < 8 || m.vertexBytes - m.stride * m.count >= 16)
            return false;
        out.push_back(m);
    }
    return true;
}

std::vector<std::array<u32, 3>> ReadTriangles(const Bytes& data, const Mesh& m)
{
    std::vector<std::array<u32, 3>> out;
    const u32 end = m.indexSize == 2 ? 0xFFFF : 0xFFFFFFFF;
    u32 a = end, b = end, length = 0;   // of the strip so far
    for (u32 i = 0; i < m.indexCount; ++i) {
        const u32 c = m.indexSize == 2 ? RdU16(data, m.indices + 2 * i) : RdU32(data, m.indices + 4 * i);
        if (c == end) {
            length = 0;
            continue;
        }
        if (++length >= 3 && a != b && b != c && a != c) {
            if (length % 2)
                out.push_back({a, b, c});
            else
                out.push_back({b, a, c});   // every other triangle in a strip is wound backwards
        }
        a = b;
        b = c;
    }
    return out;
}

u32 BonesOffset(const Bytes& data, const Mesh& m, size_t bones)
{
    for (u32 at = 8; at + 8 <= m.stride; at += 4) {
        bool fits = true;
        for (u32 v = 0; v < m.count && fits; ++v) {
            const u8* p = data.data() + m.vertices + static_cast<size_t>(m.stride) * v + at;
            fits = std::abs(p[4] + p[5] + p[6] + p[7] - 255) <= 3;
            for (int c = 0; c < 4; ++c)
                fits = fits && (!p[4 + c] || p[c] < bones);
        }
        if (fits)
            return at;
    }
    return 0;
}
