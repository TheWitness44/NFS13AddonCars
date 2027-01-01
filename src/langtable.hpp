// UI\LANGUAGE string tables (resource type 0x201), same layout as langtable.py.
#pragma once

#include "common.hpp"

struct LangTable {
    u32 version = 1;
    std::vector<std::pair<u32, std::u16string>> entries;   // the text includes the 0 at the end

    bool Parse(const Bytes& body);
    Bytes Build() const;
    void Set(u32 id, const std::u16string& textWithoutNul);
    const std::u16string* Find(u32 id) const;
};

std::u16string Utf8ToUtf16(const std::string& s);
std::string Utf16ToUtf8(const std::u16string& s);
