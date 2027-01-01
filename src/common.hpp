// Helpers shared by the whole converter.
#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fs = std::filesystem;

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;
using i16 = int16_t;
using Bytes = std::vector<u8>;

inline u32 RdU32(const Bytes& b, size_t o) { u32 v; std::memcpy(&v, b.data() + o, 4); return v; }
inline u16 RdU16(const Bytes& b, size_t o) { u16 v; std::memcpy(&v, b.data() + o, 2); return v; }
inline u64 RdU64(const Bytes& b, size_t o) { u64 v; std::memcpy(&v, b.data() + o, 8); return v; }
inline float RdF32(const Bytes& b, size_t o) { float v; std::memcpy(&v, b.data() + o, 4); return v; }
inline void WrU32(Bytes& b, size_t o, u32 v) { std::memcpy(b.data() + o, &v, 4); }
inline void WrU16(Bytes& b, size_t o, u16 v) { std::memcpy(b.data() + o, &v, 2); }
inline void WrU64(Bytes& b, size_t o, u64 v) { std::memcpy(b.data() + o, &v, 8); }
inline void WrF32(Bytes& b, size_t o, float v) { std::memcpy(b.data() + o, &v, 4); }

bool ReadWholeFile(const fs::path& path, Bytes& out);
// writes a temp file first and then swaps it in, so a crash can't leave you with half a file
bool WriteWholeFile(const fs::path& path, const Bytes& data);

u32 Crc32(const void* data, size_t len);
inline u32 Crc32(const std::string& s) { return Crc32(s.data(), s.size()); }
std::string Lower(std::string s);
std::string Fmt(const char* fmt, ...);

void LogOpen(const fs::path& path, bool append = false);
void Log(const char* fmt, ...);
void LogClose();

// a small INI reader: [section] key = value, and ';' or '#' starts a comment
struct Ini {
    std::map<std::string, std::map<std::string, std::string>> sections;   // lower-case section names
    std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>> ordered;
    bool Load(const fs::path& path);
    bool Has(const std::string& sec, const std::string& key) const;
    std::string Get(const std::string& sec, const std::string& key, const std::string& def = "") const;
};
