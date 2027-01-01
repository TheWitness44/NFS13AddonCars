#include "worldspots.hpp"

#include <algorithm>
#include <cmath>

const char* WorldSpots::kTriggers = "HAWAII\\TRIGGERS.BNDL";

namespace {
const u64 kTriggerRes = 0x00000000E4A32837ull;
// The trigger file: {+4 offset, +8 count} of 48-byte markers, the same at +0xC for 24-byte ones and at +0x14 for
// 32-byte ones, +0x1C the grid's cells {offset of an s16 index list, u16 count, 0}, +0x20 cells in x, +0x24 in z,
// +0x28 its corner x, z, +0x30 the size of a cell x, z. Indices count through the three tables one after another.
const size_t kHeader = 0x38, kMarkerSize = 48;
const size_t kRecordSize = 44;
// kinds of markers. The byte at +0x10 is the type (61 the parked car, 60 the area, 12 the swap point)
const u32 kParkedCar = 61, kArea = 0x0002003C, kSwapPoint = 12;
const u32 kBaseGame = 0x42E7;        // the spot's game pack
const u32 kSpotClass = 0x245F0C60;   // word 2 of every record
const float kPi = 3.14159265f;

struct Grid {
    u32 cells, nx, nz;
    float x0, z0, dx, dz;
    int CellX(float x) const { return std::clamp(static_cast<int>(std::floor((x - x0) / dx)), 0, static_cast<int>(nx) - 1); }
    int CellZ(float z) const { return std::clamp(static_cast<int>(std::floor((z - z0) / dz)), 0, static_cast<int>(nz) - 1); }
    bool Holds(float x, float z) const { return x >= x0 && z >= z0 && x < x0 + dx * nx && z < z0 + dz * nz; }
};

Grid ReadGrid(const Bytes& b)
{
    return {RdU32(b, 0x1C), RdU32(b, 0x20), RdU32(b, 0x24), RdF32(b, 0x28), RdF32(b, 0x2C), RdF32(b, 0x30), RdF32(b, 0x34)};
}

// the only layout we can rewrite: the three tables, the cells and the lists, one after another
bool KnownLayout(const Bytes& b)
{
    if (b.size() < kHeader || RdU32(b, 4) != kHeader)
        return false;
    const Grid g = ReadGrid(b);
    const u64 a = kHeader + 48ull * RdU32(b, 8), c = a + 24ull * RdU32(b, 0x10), d = c + 32ull * RdU32(b, 0x18);
    if (RdU32(b, 0xC) != a || RdU32(b, 0x14) != c || g.cells != d || !(g.dx > 0) || !(g.dz > 0) || !g.nx || !g.nz ||
        g.nx > 1000 || g.nz > 1000 || d + 8ull * g.nx * g.nz > b.size())
        return false;
    for (u32 k = 0; k < g.nx * g.nz; ++k)
        if (RdU32(b, g.cells + 8 * k) + 2ull * RdU16(b, g.cells + 8 * k + 4) > b.size())
            return false;
    return true;
}
}  // namespace

bool WorldSpots::Load(const fs::path& triggers, const Bytes& list, std::string* err)
{
    auto fail = [&](const char* why) {
        if (err)
            *err = why;
        return false;
    };
    std::string why;
    if (!bundle_.Load(triggers, &why))
        return fail(why.c_str());
    const Resource* r = bundle_.Find(kTriggerRes);
    if (!r || r->impCount || !KnownLayout(r->Block(0)))
        return fail("unexpected layout");
    const Bytes& b = r->Block(0);
    std::unordered_map<u32, size_t> at;
    const size_t tables[3][3] = {{RdU32(b, 4), RdU32(b, 8), 48}, {RdU32(b, 0xC), RdU32(b, 0x10), 24}, {RdU32(b, 0x14), RdU32(b, 0x18), 32}};
    for (const auto& t : tables)
        for (size_t k = 0; k < t[1]; ++k) {
            ids_.insert(RdU32(b, t[0] + t[2] * k + 12));
            at.emplace(RdU32(b, t[0] + t[2] * k + 12), t[0] + t[2] * k);
        }
    listed_ = RdU16(list, 0x14);
    for (int k = 0; k < listed_; ++k) {
        const u32 rec = RdU32(list, RdU32(list, 0x10) + 4 * k);
        ids_.insert(RdU32(list, rec + 20));
        auto m = at.find(RdU32(list, rec + 40));
        if (m != at.end())
            stock_.push_back({RdF32(b, m->second), RdF32(b, m->second + 4), RdF32(b, m->second + 8), RdU32(list, rec + 12)});
    }
    return true;
}

// Saves remember a found spot by the ids of its markers, so those can only depend on the car and the spot's number.
// None of the game's markers are in 4194304..7999999, and those numbers are still exact as a float.
u32 WorldSpots::NewId(u32 vid, int number, const char* role) const
{
    for (int salt = 0;; ++salt) {
        const u32 id = 4194304 + Crc32(Fmt("spot:%u:%d:%s:%d", vid, number, role, salt)) % (8000000 - 4194304);
        if (!ids_.count(id))
            return id;
    }
}

bool WorldSpots::Add(const SpotSpec& s, u32 vid, u32 paint, std::string* err)
{
    auto fail = [&](const std::string& why) {
        if (err)
            *err = why;
        return false;
    };
    if (listed_ + Added() >= limit_)
        return fail(Fmt("the game only has room for %d jack spots, and they're all taken", limit_));
    const Bytes& b = bundle_.Find(kTriggerRes)->Block(0);
    if (!ReadGrid(b).Holds(s.pos[0], s.pos[2]))
        return fail(Fmt("%.1f, %.1f, %.1f is outside the city", s.pos[0], s.pos[1], s.pos[2]));
    for (const Known& k : stock_)
        if (std::hypot(k.x - s.pos[0], k.z - s.pos[2]) < 5 && std::fabs(k.y - s.pos[1]) < 5)
            return fail(Fmt("%.1f, %.1f, %.1f is on top of another jack spot", s.pos[0], s.pos[1], s.pos[2]));

    const float yaw = s.heading * kPi / 360, nose = -s.pitch * kPi / 360;   // half angles
    const float q[4] = {std::cos(yaw) * std::sin(nose), std::sin(yaw) * std::cos(nose), -std::sin(yaw) * std::sin(nose),
                        std::cos(yaw) * std::cos(nose)};
    // the game puts the car at the bottom of its marker's box (0x534330)
    auto marker = [&](const char* role, u32 kind, float side, float up, float sx, float sy, float sz) {
        Marker m = {};
        m.pos[0] = s.pos[0] + side * std::cos(2 * yaw);
        m.pos[1] = s.pos[1] + up;
        m.pos[2] = s.pos[2] - side * std::sin(2 * yaw);
        m.id = NewId(vid, s.number, role);
        m.kind = kind;
        std::copy(q, q + 4, m.quat);
        m.size[0] = sx, m.size[1] = sy, m.size[2] = sz;
        ids_.insert(m.id);
        markers_.push_back(m);
        return m.id;
    };
    // the usual sizes and offsets of the stock spots
    const u32 swap = marker("swap", kSwapPoint, s.otherSide ? -3.2f : 3.2f, 0.3f, 2, 2, 4);
    const u32 area = marker("area", kArea, 0, 2.5f, 14, 7, 14);
    const u32 car = marker("car", kParkedCar, 0, 1.01f, 2.46f, 2.02f, 4.82f);
    const u32 self = NewId(vid, s.number, "spot");
    ids_.insert(self);

    u32 place = 0;
    float best = 0;
    for (const Known& k : stock_) {
        const float d = std::hypot(k.x - s.pos[0], k.z - s.pos[2]);
        if (!place || d < best) {
            best = d;
            place = k.place;
        }
    }
    records_.push_back({0, 0, kSpotClass, place, paint, self, kBaseGame, swap, area, vid, car});
    stock_.push_back({s.pos[0], s.pos[1], s.pos[2], place});
    return true;
}

bool WorldSpots::ApplyRecords(Resource& r, std::string* err) const
{
    auto fail = [&] {
        if (err)
            *err = "unexpected layout of the jack spot list in the gameplay file";
        return false;
    };
    if (records_.empty())
        return true;
    const Bytes& body = r.Block(0);
    const auto imps = r.Imports();
    const u32 count = RdU16(body, 0x14), oldTable = RdU32(body, 0x10);
    if (r.impOff + 16ull * r.impCount != body.size() || !count || oldTable + 4ull * count > r.impOff)
        return fail();
    const u32 first = RdU32(body, oldTable);
    u64 schema = 0;
    for (const auto& imp : imps)
        if ((imp.patch & 0x7FFFFFFF) == first)
            schema = imp.id;
    if (!schema)
        return fail();
    // the pointer table can't grow where it is, since the records are right after it, so we put a longer copy after
    // them
    Bytes out(body.begin(), body.begin() + r.impOff);
    auto align = [&] { out.resize((out.size() + 15) / 16 * 16); };
    align();
    const u32 table = static_cast<u32>(out.size()), total = count + static_cast<u32>(records_.size());
    out.resize(table + 4 * total);
    std::memcpy(out.data() + table, body.data() + oldTable, 4 * count);
    align();
    std::vector<std::pair<u64, u32>> links;
    for (const auto& imp : imps)
        links.push_back({imp.id, imp.patch});
    for (size_t k = 0; k < records_.size(); ++k) {
        const u32 at = static_cast<u32>(out.size());
        WrU32(out, table + 4 * (count + k), at);
        out.resize(at + kRecordSize);
        std::memcpy(out.data() + at, records_[k].data(), kRecordSize);
        links.push_back({schema, 0x80000000u | at});
    }
    align();
    WrU32(out, 0x10, table);
    WrU16(out, 0x14, static_cast<u16>(total));
    r.impOff = static_cast<u32>(out.size());
    r.impCount = static_cast<u16>(links.size());
    for (const auto& [id, patch] : links) {
        const size_t at = out.size();
        out.resize(at + 16);
        WrU64(out, at, id);
        WrU32(out, at + 8, patch);
    }
    r.SetBlock(0, std::move(out));
    return true;
}

Bytes WorldSpots::BuildTriggers(const Bytes& b) const
{
    const u32 old = RdU32(b, 8), added = static_cast<u32>(markers_.size());
    const Grid g = ReadGrid(b);
    const u32 shift = static_cast<u32>(kMarkerSize) * added, tablesEnd = g.cells;
    Bytes out(b.begin(), b.begin() + kHeader + kMarkerSize * old);
    for (const Marker& m : markers_)
        out.insert(out.end(), reinterpret_cast<const u8*>(&m), reinterpret_cast<const u8*>(&m) + sizeof(m));
    out.insert(out.end(), b.begin() + kHeader + kMarkerSize * old, b.begin() + tablesEnd);
    WrU32(out, 8, old + added);
    WrU32(out, 0xC, RdU32(b, 0xC) + shift);
    WrU32(out, 0x14, RdU32(b, 0x14) + shift);
    WrU32(out, 0x1C, g.cells + shift);

    // the cells for the new markers, which is every cell their box reaches into (with its rotation)
    std::map<u32, std::vector<u16>> extra;
    for (u32 k = 0; k < added; ++k) {
        const Marker& m = markers_[k];
        const float turn = 2 * std::atan2(m.quat[1], m.quat[3]);
        const float c = std::fabs(std::cos(turn)), s = std::fabs(std::sin(turn));
        const float hx = (c * m.size[0] + s * m.size[2]) / 2, hz = (s * m.size[0] + c * m.size[2]) / 2;
        for (int z = g.CellZ(m.pos[2] - hz); z <= g.CellZ(m.pos[2] + hz); ++z)
            for (int x = g.CellX(m.pos[0] - hx); x <= g.CellX(m.pos[0] + hx); ++x)
                extra[z * g.nx + x].push_back(static_cast<u16>(old + k));
    }
    const u32 cells = static_cast<u32>(out.size()), n = g.nx * g.nz;
    out.resize(cells + 8ull * n);
    for (u32 k = 0; k < n; ++k) {
        const u32 from = RdU32(b, g.cells + 8 * k);
        const u16 count = RdU16(b, g.cells + 8 * k + 4);
        // New markers get the indices right after the 48-byte table, so the ones of the other two tables move up. The
        // game's lists are sorted by index, so the new ones go in between.
        std::vector<u16> list;
        for (u16 i = 0; i < count; ++i)
            list.push_back(RdU16(b, from + 2 * i));
        for (u16& i : list)
            if (i >= old)
                i = static_cast<u16>(i + added);
        auto e = extra.find(k);
        if (e != extra.end())
            list.insert(list.end(), e->second.begin(), e->second.end());
        std::sort(list.begin(), list.end());
        const u32 at = static_cast<u32>(out.size());
        out.resize((at + 2 * list.size() + 3) / 4 * 4);
        std::memcpy(out.data() + at, list.data(), 2 * list.size());
        WrU32(out, cells + 8 * k, at);
        WrU16(out, cells + 8 * k + 4, static_cast<u16>(list.size()));
    }
    out.resize((out.size() + 4 + 15) / 16 * 16);   // keeps the last cell pointing inside the file, even if it's empty
    return out;
}

bool WorldSpots::SaveTriggers(const fs::path& path, std::string* err)
{
    Resource* r = bundle_.Find(kTriggerRes);
    const Bytes& b = r->Block(0);
    if (RdU32(b, 8) + RdU32(b, 0x10) + RdU32(b, 0x18) + markers_.size() > 0x7FFF) {
        if (err)
            *err = "too many markers in the world file";
        return false;
    }
    r->SetBlock(0, BuildTriggers(b));
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    if (bundle_.Save(path))
        return true;
    if (err)
        *err = "couldn't write the world file";
    return false;
}
