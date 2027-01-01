#include "carbuild.hpp"

#include <cstring>

namespace {

// The text is base64 of a CRC-32, a u16 size and that many bytes: the car's number, then a byte for what the next
// number is for. That byte also says how long it is, so older versions can skip things they don't know.
enum Tag : u8 {
    kKit, kPaint, kSound, kParts = 0x10,       // u32
    kStance = 0x80, kNote = 0x90, kBytes = 0x80,   // u8
    kZone = 0xC0, kPairs = 0xC0,               // u32 and u8
};
constexpr size_t kHead = 6, kMostZones = 60;   // more wouldn't fit in the lobby
constexpr char kDigits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

void Put(Bytes& out, u32 v, int size)
{
    for (int k = 0; k < size; ++k)
        out.push_back(static_cast<u8>(v >> 8 * k));
}

u32 Get(const Bytes& b, size_t at, int size)
{
    u32 v = 0;
    for (int k = 0; k < size; ++k)
        v |= static_cast<u32>(b[at + k]) << 8 * k;
    return v;
}

}  // namespace

std::string BuildText(const CarBuild& b)
{
    Bytes data;
    Put(data, b.car, 4);
    const auto add = [&](u32 tag, u32 value, u32 stock, int size) {
        if (value != stock) {
            Put(data, tag, 1);
            Put(data, value, size);
        }
    };
    add(kKit, b.look.kit, 0, 4);
    add(kPaint, b.look.paint, 0, 4);
    add(kSound, b.tuning.sound, 0, 4);
    for (u32 k = 0; k < kPartKindCount; ++k)
        add(kParts + k, b.look.parts[k], 0, 4);
    for (u32 k = 0; k < kStanceCount; ++k)
        add(kStance + k, b.tuning.stance[k], kStanceSet[k].stock, 1);
    for (u32 k = 0; k < kNoteCount; ++k)
        add(kNote + k, b.tuning.note[k], kNoteSet[k].stock, 1);
    size_t zones = 0;
    for (const auto& [zone, percent] : b.pulled)
        if (zones++ < kMostZones) {
            Put(data, kZone, 1);
            Put(data, zone, 4);
            Put(data, percent, 1);
        }

    Bytes all;
    Put(all, Crc32(data.data(), data.size()), 4);
    Put(all, static_cast<u32>(data.size()), 2);
    all.insert(all.end(), data.begin(), data.end());
    std::string text;
    u32 bits = 0, have = 0;
    for (const u8 c : all) {
        bits = bits << 8 | c;
        for (have += 8; have >= 6; have -= 6)
            text += kDigits[bits >> (have - 6) & 63];
    }
    if (have)
        text += kDigits[bits << (6 - have) & 63];
    return text;
}

bool ReadBuild(const std::string& text, CarBuild& b)
{
    Bytes all;
    u32 bits = 0, have = 0;
    for (const char c : text) {
        const char* digit = c ? std::strchr(kDigits, c) : nullptr;
        if (!digit)
            return false;
        bits = bits << 6 | static_cast<u32>(digit - kDigits);
        if ((have += 6) >= 8) {
            have -= 8;
            all.push_back(static_cast<u8>(bits >> have));
        }
    }
    if (all.size() < kHead + 4)
        return false;
    const size_t end = kHead + Get(all, 4, 2);
    if (end < kHead + 4 || end > all.size() || Crc32(all.data() + kHead, end - kHead) != Get(all, 0, 4))
        return false;

    CarBuild out;
    out.car = Get(all, kHead, 4);
    for (size_t at = kHead + 4; at < end;) {
        const u32 tag = all[at++];
        const int size = tag >= kPairs ? 5 : tag >= kBytes ? 1 : 4;
        if (end - at < static_cast<size_t>(size))
            return false;
        const u32 value = Get(all, at, std::min(size, 4)), percent = std::min<u32>(all[at + size - 1], 100);
        at += size;
        if (tag == kKit)
            out.look.kit = value;
        else if (tag == kPaint)
            out.look.paint = value;
        else if (tag == kSound)
            out.tuning.sound = value;
        else if (tag >= kParts && tag < kParts + kPartKindCount)
            out.look.parts[tag - kParts] = value;
        else if (tag >= kStance && tag < kStance + kStanceCount)
            out.tuning.stance[tag - kStance] = percent;
        else if (tag >= kNote && tag < kNote + kNoteCount)
            out.tuning.note[tag - kNote] = percent;
        else if (tag == kZone && out.pulled.size() < kMostZones)
            out.pulled[value] = percent;
    }
    b = std::move(out);
    return true;
}
