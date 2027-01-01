#include "bundle.hpp"

#include <fstream>

#include "third_party/miniz/miniz.h"

static const size_t kEntry = 0x48;

const Bytes& Resource::Block(int b) const
{
    static const Bytes empty;
    if (!present[b])
        return empty;
    if (!loaded_[b]) {
        const u32 size = sizes[b] & 0x0FFFFFFF;
        if (zipped) {
            cache_[b].resize(size);
            mz_ulong len = size;
            if (mz_uncompress(cache_[b].data(), &len, raw[b].data(), static_cast<mz_ulong>(raw[b].size())) != MZ_OK || len != size)
                cache_[b].clear();
        } else {
            cache_[b] = raw[b];
        }
        loaded_[b] = true;
    }
    return cache_[b];
}

void Resource::SetBlock(int b, Bytes data)
{
    cache_[b] = std::move(data);
    loaded_[b] = true;
    dirty_[b] = true;
    present[b] = true;
}

Bytes Resource::DiskBytes(int b) const
{
    if (!present[b])
        return {};
    if (!dirty_[b])
        return raw[b];
    if (!zipped)
        return cache_[b];
    mz_ulong bound = mz_compressBound(static_cast<mz_ulong>(cache_[b].size()));
    Bytes out(bound);
    if (mz_compress2(out.data(), &bound, cache_[b].data(), static_cast<mz_ulong>(cache_[b].size()), 6) != MZ_OK)
        return {};
    out.resize(bound);
    return out;
}

std::vector<Import> Resource::Imports() const
{
    std::vector<Import> out;
    if (!impCount)
        return out;
    const Bytes& b0 = Block(0);
    for (u32 k = 0; k < impCount; ++k) {
        size_t at = impOff + 16 * static_cast<size_t>(k);
        if (at + 16 > b0.size())
            break;
        out.push_back({RdU64(b0, at), RdU32(b0, at + 8), RdU32(b0, at + 12)});
    }
    return out;
}

int Resource::RemapImports(const std::unordered_map<u64, u64>& mapping)
{
    if (!impCount)
        return 0;
    Bytes b0 = Block(0);
    int changed = 0;
    for (u32 k = 0; k < impCount; ++k) {
        size_t at = impOff + 16 * static_cast<size_t>(k);
        if (at + 8 > b0.size())
            break;
        auto it = mapping.find(RdU64(b0, at));
        if (it != mapping.end()) {
            WrU64(b0, at, it->second);
            ++changed;
        }
    }
    if (changed)
        SetBlock(0, std::move(b0));
    return changed;
}

void Resource::Release() const
{
    for (int b = 0; b < 4; ++b)
        if (!dirty_[b] && loaded_[b]) {
            Bytes().swap(cache_[b]);
            loaded_[b] = false;
        }
}

bool Bundle::Load(const fs::path& path, std::string* err)
{
    Bytes data;
    auto fail = [&](const char* why) {
        if (err)
            *err = why;
        return false;
    };
    if (!ReadWholeFile(path, data))
        return fail("this file can't be read");
    if (data.size() < 0x30 || std::memcmp(data.data(), "bnd2", 4) != 0 || RdU16(data, 4) != 5)
        return fail("not a version 5 bundle");
    platform = RdU16(data, 6);
    const u32 dbgOff = RdU32(data, 0x08);
    const u32 count = RdU32(data, 0x0C);
    entriesOff = RdU32(data, 0x10);
    u32 blockOffs[4];
    for (int b = 0; b < 4; ++b)
        blockOffs[b] = RdU32(data, 0x14 + 4 * b);
    flags = RdU32(data, 0x24);
    mainId = RdU32(data, 0x28);
    // The game's files have the file size here, but DGIorio's Blender exporter writes a different offset. Nothing
    // reads it, and Save() always writes the file size.
    (void)dbgOff;
    if (entriesOff < 0x2C || entriesOff + static_cast<size_t>(count) * kEntry > data.size())
        return fail("bad entry table");
    headerPad.assign(data.begin() + 0x2C, data.begin() + entriesOff);
    res.clear();
    res.resize(count);
    for (u32 i = 0; i < count; ++i) {
        const size_t e = entriesOff + static_cast<size_t>(i) * kEntry;
        Resource& r = res[i];
        r.id = RdU64(data, e);
        u32 disk[4], offs[4];
        for (int b = 0; b < 4; ++b) {
            r.sizes[b] = RdU32(data, e + 0x08 + 4 * b);
            disk[b] = RdU32(data, e + 0x18 + 4 * b);
            offs[b] = RdU32(data, e + 0x28 + 4 * b);
        }
        r.impOff = RdU32(data, e + 0x38);
        r.type = RdU32(data, e + 0x3C);
        r.impCount = RdU16(data, e + 0x40);
        r.rflags = data[e + 0x42];
        r.stream = data[e + 0x43];
        std::memcpy(r.tail, data.data() + e + 0x44, 4);
        r.zipped = (flags & 1) != 0;
        for (int b = 0; b < 4; ++b) {
            if (!disk[b])
                continue;
            const size_t at = static_cast<size_t>(blockOffs[b]) + offs[b];
            if (at + disk[b] > data.size())
                return fail("resource data outside the file");
            r.raw[b].assign(data.begin() + at, data.begin() + at + disk[b]);
            r.present[b] = true;
        }
    }
    return true;
}

Bytes Bundle::ToBytes() const
{
    const size_t count = res.size();
    // Resources in the same stream (UI, SOUND, ...) have to be next to each other. The loader only keeps one place
    // per stream and crashes if a stream shows up again later (0xAD9910, 0xADEB10), so anything added goes to the end
    // of its stream.
    std::vector<const Resource*> rows;
    rows.reserve(count);
    std::array<bool, 256> placedStream = {};
    for (const Resource& first : res) {
        if (placedStream[first.stream])
            continue;
        placedStream[first.stream] = true;
        for (const Resource& r : res)
            if (r.stream == first.stream)
                rows.push_back(&r);
    }
    Bytes out(entriesOff + count * kEntry, 0);
    std::vector<std::array<std::pair<u32, u32>, 4>> placed(count);
    std::vector<std::array<bool, 4>> has(count);
    u32 blockOffs[4] = {};
    for (int b = 0; b < 4; ++b) {
        blockOffs[b] = static_cast<u32>(out.size());
        for (size_t i = 0; i < count; ++i) {
            const Resource& r = *rows[i];
            has[i][b] = false;
            if (!r.present[b])
                continue;
            Bytes body = r.DiskBytes(b);
            if (!(flags & 1)) {
                const u32 align = 1u << (r.sizes[b] >> 28);
                while ((out.size() - blockOffs[b]) % align)
                    out.push_back(0);
            }
            placed[i][b] = {static_cast<u32>(out.size() - blockOffs[b]), static_cast<u32>(body.size())};
            has[i][b] = true;
            out.insert(out.end(), body.begin(), body.end());
        }
    }
    const u32 size = static_cast<u32>(out.size());
    for (int b = 0; b < 4; ++b) {
        bool any = false;
        for (size_t i = 0; i < count; ++i)
            any = any || has[i][b];
        if (!any)
            blockOffs[b] = size;
    }
    std::memcpy(out.data(), "bnd2", 4);
    WrU16(out, 4, 5);
    WrU16(out, 6, platform);
    WrU32(out, 0x08, size);
    WrU32(out, 0x0C, static_cast<u32>(count));
    WrU32(out, 0x10, entriesOff);
    for (int b = 0; b < 4; ++b)
        WrU32(out, 0x14 + 4 * b, blockOffs[b]);
    WrU32(out, 0x24, flags);
    WrU32(out, 0x28, mainId);
    std::memcpy(out.data() + 0x2C, headerPad.data(), headerPad.size());
    for (size_t i = 0; i < count; ++i) {
        const Resource& r = *rows[i];
        const size_t e = entriesOff + i * kEntry;
        WrU64(out, e, r.id);
        for (int b = 0; b < 4; ++b) {
            u32 sz = r.sizes[b];
            if (r.present[b] && r.Dirty(b))
                sz = static_cast<u32>(r.Block(b).size()) | (r.sizes[b] & 0xF0000000);
            WrU32(out, e + 0x08 + 4 * b, sz);
            WrU32(out, e + 0x18 + 4 * b, has[i][b] ? placed[i][b].second : 0);
            WrU32(out, e + 0x28 + 4 * b, has[i][b] ? placed[i][b].first : 0);
        }
        WrU32(out, e + 0x38, r.impOff);
        WrU32(out, e + 0x3C, r.type);
        WrU16(out, e + 0x40, r.impCount);
        out[e + 0x42] = r.rflags;
        out[e + 0x43] = r.stream;
        std::memcpy(out.data() + e + 0x44, r.tail, 4);
    }
    return out;
}

bool Bundle::Save(const fs::path& path) const
{
    return WriteWholeFile(path, ToBytes());
}

Resource* Bundle::Find(u64 id)
{
    for (auto& r : res)
        if (r.id == id)
            return &r;
    return nullptr;
}

const Resource* Bundle::Find(u64 id) const
{
    for (auto& r : res)
        if (r.id == id)
            return &r;
    return nullptr;
}

bool Bundle::ReadTable(const fs::path& path, std::vector<std::pair<u64, u32>>& out)
{
    std::ifstream f(path, std::ios::binary);
    if (!f)
        return false;
    u8 head[0x30];
    if (!f.read(reinterpret_cast<char*>(head), sizeof(head)))
        return false;
    if (std::memcmp(head, "bnd2", 4) != 0 || head[4] != 5 || head[5] != 0)
        return false;
    u32 count, entries;
    std::memcpy(&count, head + 0x0C, 4);
    std::memcpy(&entries, head + 0x10, 4);
    if (count > 200000)
        return false;
    Bytes table(static_cast<size_t>(count) * kEntry);
    f.seekg(entries);
    if (!f.read(reinterpret_cast<char*>(table.data()), table.size()))
        return false;
    out.clear();
    out.reserve(count);
    for (u32 i = 0; i < count; ++i)
        out.push_back({RdU64(table, i * kEntry), RdU32(table, i * kEntry + 0x3C)});
    return true;
}
