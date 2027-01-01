#include "damage.hpp"

#include <algorithm>

#include "carmesh.hpp"

namespace {

constexpr u32 kSkeletonType = 0xB2, kClipsType = 0xB0, kInstanceType = 0x15;
constexpr u64 kDamageBehaviour = 0x0100000000002AA2;   // the layout of a VehicleDamageBehaviour
constexpr u32 kZones = 8;
constexpr u32 kNoTrack = 0xFF;

// A skeleton: +2 u16 bone count, +4 pointer to the bones (0x30 bytes each, parent at +0x20), +0xC pointer to the
// hashes of their names.
bool ReadBones(const Bundle& car, std::vector<int>& parents, std::vector<u32>& names)
{
    for (const Resource& r : car.res) {
        if (r.type != kSkeletonType)
            continue;
        const Bytes& d = r.Block(0);
        if (d.size() < 0x10)
            continue;
        const u32 n = RdU16(d, 2), at = RdU32(d, 4), name = RdU32(d, 0xC);
        if (n <= parents.size() || at + 0x30ull * n > d.size() || name + 4ull * n > d.size())   // the car's skeleton is
                                                                                                // the biggest one, the
                                                                                                // small ones are for
                                                                                                // wheels
            continue;
        parents.clear();
        names.clear();
        for (u32 k = 0; k < n; ++k) {
            parents.push_back(static_cast<int>(RdU32(d, at + 0x30 * k + 0x20)));
            names.push_back(RdU32(d, name + 4 * k));
        }
    }
    return !parents.empty();
}

// Clips: +2 u16 count, +8 pointer to their offsets. A clip: +4 keys, +8 bones, +0x14 sizes, +0x50 which size track
// each bone uses, +0x58 the sizes.
bool ReadPieces(const Resource& r, size_t bones, std::map<u32, DamagePiece>& pieces)
{
    const Bytes& d = r.Block(0);
    if (d.size() < 0x10 || RdU16(d, 2) != kZones || RdU32(d, 8) + 4ull * kZones > d.size())
        return false;
    for (u32 zone = 0; zone < kZones; ++zone) {
        const size_t t = RdU32(d, RdU32(d, 8) + 4 * zone);
        if (t + 0x5C > d.size())
            return false;
        const u32 keys = RdU32(d, t + 4), n = RdU32(d, t + 8), sizes = RdU32(d, t + 0x14);
        const size_t map = t + RdU32(d, t + 0x50), size = t + RdU32(d, t + 0x58);
        if (n != bones || keys < 2 || keys > 1000 || map + n > d.size() || size + 4ull * keys * sizes > d.size())
            return false;
        for (u32 b = 0; b < n; ++b) {
            if (d[map + b] == kNoTrack || d[map + b] >= sizes)
                continue;
            for (u32 k = 0; k < keys; ++k)
                if (RdF32(d, size + 4 * (static_cast<size_t>(k) * sizes + d[map + b])) < 0.5f) {
                    pieces.insert({b, {zone, 100 * k / (keys - 1)}});
                    break;
                }
        }
    }
    return true;
}

// A VehicleDamageBehaviour: +0x24 pointer to the joints, +0x30 u16 count. They're 0xC0 bytes each, with the bone's
// name at +0x90 (offset from there, length).
constexpr size_t kJoint = 0xC0;

bool FindJoints(const Resource& r, size_t& at, size_t& n)
{
    if (r.type != kInstanceType)
        return false;
    const std::vector<Import> imports = r.Imports();
    if (std::none_of(imports.begin(), imports.end(), [](const Import& i) { return i.id == kDamageBehaviour && !(i.patch & 0xFFFF); }))
        return false;
    const Bytes& d = r.Block(0);
    if (d.size() < 0x32)
        return false;
    at = RdU32(d, 0x24);
    n = RdU16(d, 0x30);
    return at + kJoint * n <= d.size();
}

void ReadJoints(const Bundle& car, const std::vector<u32>& names, std::map<u32, std::string>& joints)
{
    constexpr size_t kName = 0x90;
    for (const Resource& r : car.res) {
        size_t at, n;
        if (!FindJoints(r, at, n))
            continue;
        const Bytes& d = r.Block(0);
        for (size_t k = 0; k < n; ++k) {
            const size_t name = at + kJoint * k + kName, text = name + RdU32(d, name), length = RdU32(d, name + 4);
            if (text + length > d.size())
                continue;
            std::string s(d.begin() + text, d.begin() + text + length);
            s.resize(std::min(s.size(), s.find('\0')));
            const auto bone = std::find(names.begin(), names.end(), ~Crc32(s));
            if (bone != names.end())
                joints[static_cast<u32>(bone - names.begin())] = s;
        }
    }
}

class Checker {
public:
    Checker(const Resource& model, const std::vector<u32>& pieceOf, DamageReport& out) : model_(model), pieceOf_(pieceOf), out_(out) {}

    void Check(const Mesh& m, u32 at)
    {
        const Bytes& data = model_.Block(1);
        own_.assign(m.count, 0);
        for (u32 v = 0; v < m.count; ++v) {
            const u8* p = data.data() + m.vertices + static_cast<size_t>(m.stride) * v + at;
            std::map<u32, int> held;
            for (int c = 0; c < 4; ++c)
                if (p[4 + c])
                    held[pieceOf_[p[c]]] += p[4 + c];
            out_.loose += held.size() > 1 || held.begin()->first;
            own_[v] = std::max_element(held.begin(), held.end(), [](auto& a, auto& b) { return a.second < b.second; })->first;
            for (const auto& other : held)
                if (other.first != own_[v]) {
                    DamageFault& f = Fault(own_[v], other.first);
                    ++f.points;
                    Add(f, data, m, v, v);
                }
        }
        std::set<std::pair<u32, u32>> edges;
        for (const std::array<u32, 3>& v : ReadTriangles(data, m)) {
            for (int c = 0; c < 3; ++c) {
                const u32 a = v[c], b = v[(c + 1) % 3];
                if (own_[a] != own_[b] && edges.insert(std::minmax(a, b)).second) {
                    DamageFault& f = Fault(own_[a], own_[b]);
                    ++f.edges;
                    Add(f, data, m, a, b);
                }
            }
        }
    }

private:
    DamageFault& Fault(u32 a, u32 b) { return out_.faults[{model_.id, std::minmax(a, b)}]; }

    static void Add(DamageFault& f, const Bytes& data, const Mesh& m, u32 a, u32 b)
    {
        const float n = static_cast<float>(f.points + f.edges);
        const std::array<float, 3> p = ReadPoint(data, m, a), q = ReadPoint(data, m, b);
        for (size_t c = 0; c < 3; ++c)
            f.at[c] += ((p[c] + q[c]) / 2 - f.at[c]) / n;
    }

    const Resource& model_;
    const std::vector<u32>& pieceOf_;
    DamageReport& out_;
    std::vector<u32> own_;
};

}  // namespace

const char* DamageZone(u32 zone)
{
    static const char* const names[kZones] = {"front", "rear", "left", "right", "front left", "front right", "rear left", "rear right"};
    return zone < kZones ? names[zone] : "?";
}

bool ReadDamageRig(const Bundle& car, DamageRig& rig, std::string* why)
{
    rig = {};
    std::vector<u32> names;
    if (!ReadBones(car, rig.parents, names)) {
        *why = "it has no skeleton";
        return false;
    }
    bool clips = false;
    for (const Resource& r : car.res) {
        std::map<u32, DamagePiece> pieces;
        if (r.type == kClipsType && ReadPieces(r, rig.parents.size(), pieces)) {   // nothing comes off if the car keeps
                                                                                   // its shape
            clips = true;
            if (rig.pieces.empty())
                rig.pieces = std::move(pieces);
        }
    }
    if (!clips) {
        *why = "it has no crash clips";
        return false;
    }
    for (size_t b = 0; b < rig.parents.size(); ++b) {
        const int up = rig.parents[b];
        rig.pieceOf.push_back(rig.pieces.count(static_cast<u32>(b)) ? static_cast<u32>(b)
                                                                   : up >= 0 && up < static_cast<int>(b) ? rig.pieceOf[up] : 0);
    }
    ReadJoints(car, names, rig.joints);
    return true;
}

// Sets every key of a clip to the first one, where the car is undamaged. A clip also has +0xC turns, +0x10 moves,
// +0x3C the moves (4 floats each) and +0x4C the turns (a u32 each).
static void HoldClips(Resource& r)
{
    Bytes d = r.Block(0);
    for (u32 zone = 0; zone < kZones; ++zone) {
        const size_t t = RdU32(d, RdU32(d, 8) + 4 * zone);
        const u32 keys = RdU32(d, t + 4);
        for (const auto& [count, tracks, size] : {std::array<u32, 3>{0xC, 0x4C, 4}, {0x10, 0x3C, 16}, {0x14, 0x58, 4}}) {
            const size_t row = static_cast<size_t>(size) * RdU32(d, t + count), at = t + RdU32(d, t + tracks);
            for (u32 k = 1; k < keys && at + row * (k + 1) <= d.size(); ++k)
                std::copy_n(d.begin() + at, row, d.begin() + at + row * k);
        }
    }
    r.SetBlock(0, std::move(d));
}

// A joint: +0x10, +0x20, +0x30 how far it swings each way in degrees, +0xAC pointer to its steps, +0xB2 u16 count. A
// step (0x18 bytes): +0x10 the damage, +0x14 how loose it is from there on, 0 to 1. Without steps, it's as loose as
// the damage.
static void LockJoints(Resource& r, size_t at, size_t n)
{
    constexpr size_t kStep = 0x18;
    Bytes d = r.Block(0);
    for (size_t k = 0; k < n; ++k) {
        const size_t joint = at + kJoint * k, steps = RdU32(d, joint + 0xAC), count = RdU16(d, joint + 0xB2);
        for (size_t s = 0; s < count && steps + kStep * (s + 1) <= d.size(); ++s)
            WrF32(d, steps + kStep * s + 0x14, 0);
        for (size_t c = 0; c < 6 && !count; ++c)
            WrF32(d, joint + 0x10 + 0x10 * (c / 2) + 4 * (c % 2), 0);
    }
    r.SetBlock(0, std::move(d));
}

bool KeepShape(Bundle& car, std::string* why)
{
    DamageRig rig;
    if (!ReadDamageRig(car, rig, why))
        return false;
    bool locked = false;
    for (Resource& r : car.res) {
        std::map<u32, DamagePiece> pieces;
        size_t at, n;
        if (r.type == kClipsType && ReadPieces(r, rig.parents.size(), pieces))
            HoldClips(r);
        if (FindJoints(r, at, n)) {
            LockJoints(r, at, n);
            locked = true;
        }
    }
    if (!locked)
        *why = "it has no damage behaviour, so its doors and bonnet can't be kept from swinging";
    return locked;
}

bool CheckDamage(const Bundle& car, DamageReport& out, std::string* why)
{
    DamageRig rig;
    if (!ReadDamageRig(car, rig, why))
        return false;
    out.pieces = rig.pieces;
    for (const Resource& r : car.res) {
        std::vector<Mesh> meshes;
        if (r.type != kRenderableType || !ReadMeshes(r, meshes))
            continue;
        Checker checker(r, rig.pieceOf, out);
        bool skinned = false;
        for (const Mesh& m : meshes)
            if (const u32 at = BonesOffset(r.Block(1), m, rig.parents.size())) {
                checker.Check(m, at);
                skinned = true;
            }
        out.models += skinned;
        r.Release();
    }
    return true;
}
