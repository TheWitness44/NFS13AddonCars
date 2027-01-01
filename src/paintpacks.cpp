#include "paintpacks.hpp"

#include <algorithm>
#include <cmath>

#include "genesys.hpp"
#include "logo.hpp"

namespace {
// The collection: +0x10 group pointers, +0x14 u16 count. A group: +0x0C id, +0x10 pack pointers, +0x14 u8 count. A
// pack: +0x0C and +0x10 paint (metallic or gloss, and the game uses the first one that isn't 0), +0x14 id, +0x18
// picture, +0x1C livery, +0x20 name.
constexpr u32 kGroupSize = 0x18, kPackSize = 0x24;
}  // namespace

std::vector<PaintGroup> ReadPaintGroups(const Resource& r)
{
    std::vector<PaintGroup> out;
    const Bytes& b = r.Block(0);
    if (b.size() < 0x18)
        return out;
    const u32 list = RdU32(b, 0x10), count = RdU16(b, 0x14);
    for (u32 k = 0; k < count && list + 4ull * (k + 1) <= b.size(); ++k) {
        const u32 g = RdU32(b, list + 4 * k);
        if (g + static_cast<u64>(kGroupSize) > b.size())
            return {};
        PaintGroup group;
        group.id = RdU32(b, g + 0x0C);
        const u32 packs = RdU32(b, g + 0x10);
        for (u32 i = 0; i < b[g + 0x14]; ++i) {
            const u32 p = packs + 4ull * (i + 1) <= b.size() ? RdU32(b, packs + 4 * i) : 0xFFFFFFFF;
            if (p + static_cast<u64>(kPackSize) > b.size())
                return {};
            PaintPack pack;
            pack.paint = RdU32(b, p + 0x0C) ? RdU32(b, p + 0x0C) : RdU32(b, p + 0x10);
            pack.id = RdU32(b, p + 0x14);
            pack.image = RdU32(b, p + 0x18);
            pack.livery = RdU32(b, p + 0x1C);
            pack.name = RdU32(b, p + 0x20);
            group.packs.push_back(pack);
        }
        out.push_back(std::move(group));
    }
    return out;
}

bool AddPaintGroups(Resource& r, const std::vector<PaintGroup>& groups)
{
    const Bytes& body = r.Block(0);
    if (ReadPaintGroups(r).empty() || r.impOff + 16ull * r.impCount != body.size())
        return false;
    // a group and a pack from the game, so we can copy their headers and schemas
    const u32 list = RdU32(body, 0x10), count = RdU16(body, 0x14);
    u32 group0 = 0, pack0 = 0;
    for (u32 k = 0; k < count && !pack0; ++k) {
        group0 = RdU32(body, list + 4 * k);
        if (body[group0 + 0x14])
            pack0 = RdU32(body, RdU32(body, group0 + 0x10));
    }
    u64 groupSchema = 0, packSchema = 0;
    for (const auto& imp : r.Imports()) {
        if ((imp.patch & 0x7FFFFFFF) == group0)
            groupSchema = imp.id;
        if ((imp.patch & 0x7FFFFFFF) == pack0)
            packSchema = imp.id;
    }
    if (!pack0 || !groupSchema || !packSchema)
        return false;

    Bytes out(body.begin(), body.begin() + r.impOff);
    std::vector<std::pair<u64, u32>> added;
    auto room = [&](size_t n) {
        const u32 at = static_cast<u32>(out.size());
        out.resize(out.size() + n);
        return at;
    };
    std::vector<u32> starts;
    for (const PaintGroup& g : groups) {
        const u32 at = room(kGroupSize);
        std::copy(body.begin() + group0, body.begin() + group0 + 0x0C, out.begin() + at);
        added.push_back({groupSchema, at});
        starts.push_back(at);
        const u32 n = static_cast<u32>(std::min(g.packs.size(), kMaxPacks)), pointers = room(4 * n);
        WrU32(out, at + 0x0C, g.id);
        WrU32(out, at + 0x10, pointers);
        out[at + 0x14] = static_cast<u8>(n);
        for (u32 i = 0; i < n; ++i) {
            const PaintPack& pack = g.packs[i];
            const u32 p = room(kPackSize);
            std::copy(body.begin() + pack0, body.begin() + pack0 + 0x0C, out.begin() + p);
            added.push_back({packSchema, p});
            WrU32(out, pointers + 4 * i, p);
            WrU32(out, p + 0x0C, pack.paint);
            WrU32(out, p + 0x10, 0);
            WrU32(out, p + 0x14, pack.id);
            WrU32(out, p + 0x18, pack.image);
            WrU32(out, p + 0x1C, pack.livery);
            WrU32(out, p + 0x20, pack.name);
        }
    }
    const u32 all = room(4 * (count + starts.size()));
    for (u32 k = 0; k < count; ++k)
        WrU32(out, all + 4 * k, RdU32(body, list + 4 * k));
    for (size_t k = 0; k < starts.size(); ++k)
        WrU32(out, all + 4 * (count + static_cast<u32>(k)), starts[k]);
    WrU32(out, 0x10, all);
    WrU16(out, 0x14, static_cast<u16>(count + starts.size()));
    SetGrownBody(r, std::move(out), added);
    return true;
}

Bytes PaintSwatch(u32 rgb)
{
    // looks like the game's: a slanted strip, lit from above, with a reflection on the top half
    Bytes out(static_cast<size_t>(kThumbW) * kThumbH * 4, 0);
    constexpr int kTop = 3, kBottom = 29;
    constexpr double kLeftTop = 19.5, kLeftBottom = 5.0, kWidth = 37.5;
    for (int y = kTop; y < kBottom; ++y) {
        const double t = (y + 0.5 - kTop) / (kBottom - kTop), left = kLeftTop + (kLeftBottom - kLeftTop) * t;
        const double light = y < 8 ? 0.80 : y < 16 ? 1.0 : 0.95 - 0.35 * (y - 16) / (kBottom - 16);
        const double glare = y >= 8 && y < 16 ? 0.18 + 0.12 * (y - 8) / 8 : 0.0;
        for (int x = 0; x < kThumbW; ++x) {
            const double cover = std::clamp(std::min(x + 1 - left, left + kWidth - x), 0.0, 1.0);
            u8* p = out.data() + (static_cast<size_t>(y) * kThumbW + x) * 4;
            for (int c = 0; c < 3; ++c) {
                const double v = ((rgb >> (16 - 8 * c)) & 255) / 255.0 * light;
                p[c] = static_cast<u8>(255 * (v + (1 - v) * glare) + 0.5);
            }
            p[3] = static_cast<u8>(255 * cover + 0.5);
        }
    }
    return out;
}

Bytes SpeakerPicture()
{
    constexpr int kFine = 4;   // splits each pixel into 16 parts and makes it as white as how many are inside
    const auto inside = [](float x, float y) {   // from the middle of the back of the cone
        const float up = std::abs(y);
        if (x >= -6 && x < 0)
            return up < 4;
        if (x >= 0 && x < 8)
            return up < 4 + x;
        const float r = std::hypot(x - 4, y);
        return x > 4 && up < (x - 4) * 1.1f && ((r > 8.5f && r < 10.5f) || (r > 13 && r < 15));
    };
    Bytes out(static_cast<size_t>(kThumbW) * kThumbH * 4, 255);
    for (int y = 0; y < kThumbH; ++y)
        for (int x = 0; x < kThumbW; ++x) {
            int in = 0;
            for (int k = 0; k < kFine * kFine; ++k)
                in += inside(x - 25 + (k % kFine + 0.5f) / kFine, y - kThumbH / 2 + (k / kFine + 0.5f) / kFine);
            out[(static_cast<size_t>(y) * kThumbW + x) * 4 + 3] = static_cast<u8>(255 * in / (kFine * kFine));
        }
    return out;
}

std::string ColourName(u32 rgb)
{
    const double r = (rgb >> 16 & 255) / 255.0, g = (rgb >> 8 & 255) / 255.0, b = (rgb & 255) / 255.0;
    const double v = std::max({r, g, b}), c = v - std::min({r, g, b});
    if (v < 0.14)
        return "BLACK";
    if (c / v < 0.14)
        return v > 0.85 ? "WHITE" : v > 0.6 ? "SILVER" : "GREY";
    double h = v == r ? 60 * (g - b) / c : v == g ? 120 + 60 * (b - r) / c : 240 + 60 * (r - g) / c;
    if (h < 0)
        h += 360;
    if (h >= 12 && h < 50 && v < 0.55)
        return "BROWN";
    const char* name = h < 12 || h >= 345 ? "RED" : h < 42 ? "ORANGE" : h < 68 ? "YELLOW" : h < 165 ? "GREEN"
                       : h < 195 ? "TURQUOISE" : h < 255 ? "BLUE" : h < 300 ? "PURPLE" : "PINK";
    return (v < 0.4 ? "DARK " : "") + std::string(name);
}
