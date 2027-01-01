#include "langtable.hpp"

bool LangTable::Parse(const Bytes& body)
{
    if (body.size() < 16)
        return false;
    version = RdU32(body, 0);
    const u32 n = RdU32(body, 4), idsOff = RdU32(body, 8), pairsOff = RdU32(body, 12);
    if (idsOff + 4ull * n > body.size() || pairsOff + 8ull * n > body.size())
        return false;
    entries.clear();
    entries.reserve(n);
    for (u32 i = 0; i < n; ++i) {
        const u32 id = RdU32(body, idsOff + 4 * i);
        const u32 off = RdU32(body, pairsOff + 8 * i), len = RdU32(body, pairsOff + 8 * i + 4);
        if (off + 2ull * len > body.size())
            return false;
        std::u16string text(len, u'\0');
        std::memcpy(text.data(), body.data() + off, 2ull * len);
        entries.push_back({id, std::move(text)});
    }
    return true;
}

Bytes LangTable::Build() const
{
    const u32 n = static_cast<u32>(entries.size());
    const u32 idsOff = 0x10, pairsOff = idsOff + 4 * n;
    const u32 stringsOff = (pairsOff + 8 * n + 15) & ~15u;
    Bytes out(stringsOff, 0);
    WrU32(out, 0, version);
    WrU32(out, 4, n);
    WrU32(out, 8, idsOff);
    WrU32(out, 12, pairsOff);
    for (u32 i = 0; i < n; ++i) {
        const auto& e = entries[i];
        WrU32(out, idsOff + 4 * i, e.first);
        WrU32(out, pairsOff + 8 * i, static_cast<u32>(out.size()));
        WrU32(out, pairsOff + 8 * i + 4, static_cast<u32>(e.second.size()));
        const u8* p = reinterpret_cast<const u8*>(e.second.data());
        out.insert(out.end(), p, p + 2 * e.second.size());
    }
    while (out.size() % 16)
        out.push_back(0);
    return out;
}

void LangTable::Set(u32 id, const std::u16string& textWithoutNul)
{
    std::u16string text = textWithoutNul;
    text.push_back(u'\0');
    for (auto& e : entries)
        if (e.first == id) {
            e.second = text;
            return;
        }
    size_t at = 0;
    while (at < entries.size() && entries[at].first < id)
        ++at;
    entries.insert(entries.begin() + at, {id, text});
}

const std::u16string* LangTable::Find(u32 id) const
{
    for (const auto& e : entries)
        if (e.first == id)
            return &e.second;
    return nullptr;
}

std::u16string Utf8ToUtf16(const std::string& s)
{
    std::u16string out;
    for (size_t i = 0; i < s.size();) {
        u32 c = static_cast<u8>(s[i]);
        int extra = c < 0x80 ? 0 : c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;
        if (extra)
            c &= 0x3F >> extra;
        ++i;
        for (int k = 0; k < extra && i < s.size(); ++k, ++i)
            c = (c << 6) | (static_cast<u8>(s[i]) & 0x3F);
        if (c >= 0x10000) {
            c -= 0x10000;
            out.push_back(static_cast<char16_t>(0xD800 + (c >> 10)));
            out.push_back(static_cast<char16_t>(0xDC00 + (c & 0x3FF)));
        } else {
            out.push_back(static_cast<char16_t>(c));
        }
    }
    return out;
}

std::string Utf16ToUtf8(const std::u16string& s)
{
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        u32 c = s[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000)
            c = 0x10000 + ((c - 0xD800) << 10) + (s[++i] - 0xDC00);
        if (c < 0x80) {
            out += static_cast<char>(c);
        } else if (c < 0x800) {
            out += static_cast<char>(0xC0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            out += static_cast<char>(0xE0 | (c >> 12));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (c >> 18));
            out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return out;
}
