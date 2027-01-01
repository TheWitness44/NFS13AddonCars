// Reads and writes the converter's binary files.
#pragma once

#include "common.hpp"

class ByteWriter {
public:
    Bytes out;
    void Raw(const void* p, size_t n) { out.insert(out.end(), static_cast<const u8*>(p), static_cast<const u8*>(p) + n); }
    void U32(u32 v) { Raw(&v, 4); }
    void U64(u64 v) { Raw(&v, 8); }
    void Str(const std::string& s)
    {
        U32(static_cast<u32>(s.size()));
        Raw(s.data(), s.size());
    }
};

// ok turns false once something is missing, and every read after that comes back empty
class ByteReader {
public:
    explicit ByteReader(const Bytes& b) : b_(b) {}
    bool ok = true;
    void Raw(void* p, size_t n)
    {
        ok = ok && n <= b_.size() - at_;
        if (!ok || !n)
            return;
        std::memcpy(p, b_.data() + at_, n);
        at_ += n;
    }
    u32 U32()
    {
        u32 v = 0;
        Raw(&v, 4);
        return v;
    }
    u64 U64()
    {
        u64 v = 0;
        Raw(&v, 8);
        return v;
    }
    u32 Count(size_t each)   // for things that take at least this many bytes
    {
        const u32 n = U32();
        ok = ok && n <= (b_.size() - at_) / each;
        return ok ? n : 0;
    }
    std::string Str()
    {
        std::string s(Count(1), 0);
        Raw(s.data(), s.size());
        return s;
    }

private:
    const Bytes& b_;
    size_t at_ = 0;
};
