// NFS Most Wanted (2012) PC bundles (BND2 version 5), same layout as bnd2.py.
#pragma once

#include "common.hpp"

struct Import {
    u64 id;
    u32 patch;   // offset in block 0 the loader patches, with bit 31 set
    u32 pad;
};

class Resource {
public:
    u64 id = 0;
    u32 type = 0;
    u32 sizes[4] = {};       // uncompressed size | alignment << 28
    u32 impOff = 0;
    u16 impCount = 0;
    u8 rflags = 0;
    u8 stream = 0;
    u8 tail[4] = {};
    Bytes raw[4];            // bytes as stored in the file
    bool present[4] = {};
    bool zipped = false;

    const Bytes& Block(int b) const;            // empty if the block isn't there or is broken
    void SetBlock(int b, Bytes data);
    bool Dirty(int b) const { return dirty_[b]; }
    Bytes DiskBytes(int b) const;
    std::vector<Import> Imports() const;
    int RemapImports(const std::unordered_map<u64, u64>& mapping);
    void Release() const;                       // drops decompressed copies of blocks that weren't changed

private:
    mutable Bytes cache_[4];
    mutable bool loaded_[4] = {};
    bool dirty_[4] = {};
};

class Bundle {
public:
    bool Load(const fs::path& path, std::string* err = nullptr);
    Bytes ToBytes() const;
    bool Save(const fs::path& path) const;
    Resource* Find(u64 id);
    const Resource* Find(u64 id) const;

    // only reads the header and entry table: (id, type) of every resource
    static bool ReadTable(const fs::path& path, std::vector<std::pair<u64, u32>>& out);

    std::vector<Resource> res;
    u16 platform = 1;
    u32 entriesOff = 0x70;
    u32 flags = 0;
    u32 mainId = 0;
    Bytes headerPad;
};
