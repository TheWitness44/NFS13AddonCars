#include "sculpt.hpp"

#include <algorithm>
#include <cmath>

#include "carmesh.hpp"
#include "paintpacks.hpp"

namespace {

constexpr char kFileMagic[4] = {'S', 'C', 'L', 'P'}, kTableMagic[4] = {'S', 'C', 'L', 'T'};
constexpr u32 kVersion = 1;
constexpr u32 kMaxMarks = 0xFFFF;

i16 RdI16(const Bytes& b, size_t at) { return static_cast<i16>(RdU16(b, at)); }

// in the layouts that have a tangent frame, it's the last four words of a vertex, so all of those have the same
// length
u32 TurnOffset(const Bytes& data, const Mesh& m)
{
    if (m.stride < 16)
        return 0;
    const u32 at = m.stride - 8;
    for (u32 v = 0; v < m.count; ++v) {
        double sum = 0;
        for (u32 c = 0; c < 4; ++c) {
            const double x = RdI16(data, m.vertices + m.stride * v + at + 2 * c) / 32767.0;
            sum += x * x;
        }
        if (std::fabs(std::sqrt(sum) - 1) > 0.01)
            return 0;
    }
    return at;
}

// finds the points of a mesh that are different
bool Compare(const Bytes& a, const Mesh& m, u32 turn, const Bytes& b, const Mesh& pulled, std::vector<SculptPoint>& out)
{
    if (m.count > 0x10000 || m.count != pulled.count || m.stride != pulled.stride || m.indexBytes != pulled.indexBytes ||
        !std::equal(a.begin() + m.indices, a.begin() + m.indices + m.indexBytes, b.begin() + pulled.indices))
        return false;
    for (u32 v = 0; v < m.count; ++v) {
        const size_t p = m.vertices + static_cast<size_t>(m.stride) * v, q = pulled.vertices + static_cast<size_t>(m.stride) * v;
        SculptPoint point = {static_cast<u16>(v), {}, {}};
        bool moved = false;
        for (int c = 0; c < 3; ++c) {
            const int d = RdI16(b, q + 2 * c) - RdI16(a, p + 2 * c);
            point.move[c] = static_cast<i16>(std::clamp(d, -32767, 32767));
            moved = moved || std::abs(d) > 1;   // one unit (0.3 mm) is just rounding
        }
        if (turn) {
            double from[4], to[4], dot = 0, change = 0;
            for (int c = 0; c < 4; ++c) {
                from[c] = RdI16(a, p + turn + 2 * c);
                to[c] = RdI16(b, q + turn + 2 * c);
                dot += from[c] * to[c];
            }
            for (int c = 0; c < 4; ++c) {   // a frame and its negative are the same rotation
                const double d = (dot < 0 ? -to[c] : to[c]) - from[c];
                point.turn[c] = static_cast<i16>(std::lround(d / 2));
                change += d * d;
            }
            moved = moved || std::sqrt(change) > 0.005 * 32767;   // half a degree
        }
        if (moved)
            out.push_back(point);
    }
    return true;
}

// reading and writing the files
bool Header(ByteReader& r, const char (&magic)[4])
{
    char m[4] = {};
    r.Raw(m, 4);
    return r.U32() == kVersion && std::memcmp(m, magic, 4) == 0 && r.ok;
}

// gets the mark of the model a renderable is on. That's the menu part it shows with, 0 for the body
u16 ModelMark(const Bundle& car, u32 renderable)
{
    constexpr u32 kModelType = 0x51;
    for (const Resource& r : car.res)
        if (r.type == kModelType)
            for (const Import& imp : r.Imports())
                if (static_cast<u32>(imp.id) == renderable)
                    return r.Block(0).size() < kModelMark + 2 ? 0 : RdU16(r.Block(0), kModelMark);
    return 0;
}

bool Same(const SculptPart& a, const SculptPart& b)
{
    const auto bytes = [](const auto& x, const auto& y) {
        return x.size() == y.size() && (x.empty() || std::memcmp(x.data(), y.data(), x.size() * sizeof x[0]) == 0);
    };
    return a.id == b.id && bytes(a.meshes, b.meshes) &&
           std::equal(a.pulls.begin(), a.pulls.end(), b.pulls.begin(), b.pulls.end(), [&](const SculptPull& p, const SculptPull& q) {
               return p.zone == q.zone && p.mesh == q.mesh && bytes(p.points, q.points);
           });
}

}  // namespace

void WriteSculptParts(ByteWriter& w, const std::vector<SculptPart>& parts)
{
    w.U32(static_cast<u32>(parts.size()));
    for (const SculptPart& p : parts) {
        w.U32(p.id);
        w.U32(static_cast<u32>(p.meshes.size()));
        for (const SculptMeshInfo& m : p.meshes)
            w.Raw(&m, sizeof m);
        w.U32(static_cast<u32>(p.pulls.size()));
        for (const SculptPull& pull : p.pulls) {
            w.U32(pull.zone | static_cast<u32>(pull.mesh) << 16);
            w.U32(static_cast<u32>(pull.points.size()));
            w.Raw(pull.points.data(), pull.points.size() * sizeof(SculptPoint));
        }
    }
}

std::vector<SculptPart> ReadSculptParts(ByteReader& r, size_t zones)
{
    std::vector<SculptPart> parts(r.Count(12));
    for (SculptPart& p : parts) {
        p.id = r.U32();
        p.meshes.resize(r.Count(sizeof(SculptMeshInfo)));
        for (SculptMeshInfo& m : p.meshes)
            r.Raw(&m, sizeof m);
        p.pulls.resize(r.Count(8));
        for (SculptPull& pull : p.pulls) {
            const u32 where = r.U32();
            pull.zone = static_cast<u16>(where);
            pull.mesh = static_cast<u16>(where >> 16);
            pull.points.resize(r.Count(sizeof(SculptPoint)));
            r.Raw(pull.points.data(), pull.points.size() * sizeof(SculptPoint));
            r.ok = r.ok && pull.zone < zones && pull.mesh < p.meshes.size();
            for (const SculptPoint& point : pull.points)
                r.ok = r.ok && point.vertex < p.meshes[pull.mesh].vertices;
            if (!r.ok)
                return {};
        }
    }
    return parts;
}

fs::path SculptPath(const fs::path& carFile)
{
    fs::path p = carFile;
    return carFile.empty() ? p : p.replace_extension(L".sculpt");
}

bool SculptFile::Load(const fs::path& p, std::string* why)
{
    Bytes b;
    zones.clear();
    parts.clear();
    if (!ReadWholeFile(p, b)) {
        if (why)
            *why = "it can't be read";
        return false;
    }
    ByteReader r(b);
    if (Header(r, kFileMagic)) {
        zones.resize(r.Count(4));
        for (std::string& z : zones)
            z = r.Str();
        parts = ReadSculptParts(r, zones.size());
        if (r.ok && !zones.empty())
            return true;
    }
    if (why)
        *why = "it's damaged, or a different version of NFS13AddonCars.exe made it";
    return false;
}

bool SculptFile::Save(const fs::path& p) const
{
    ByteWriter w;
    w.Raw(kFileMagic, 4);
    w.U32(kVersion);
    w.U32(static_cast<u32>(zones.size()));
    for (const std::string& z : zones)
        w.Str(z);
    WriteSculptParts(w, parts);
    return WriteWholeFile(p, w.out);
}

bool SculptTable::Load(const fs::path& p)
{
    Bytes b;
    *this = {};
    if (!ReadWholeFile(p, b))
        return false;
    ByteReader r(b);
    if (Header(r, kTableMagic)) {
        stamp = r.Str();
        zones.resize(r.Count(16));
        for (SculptZone& z : zones) {
            z.pack = r.U32();
            z.car = r.U32();
            z.start = r.U32();
            for (u32 n = r.Count(8); n && r.ok; --n) {
                const u32 file = r.U32();
                z.shows.insert({file, static_cast<u16>(r.U32())});
            }
        }
        parts = ReadSculptParts(r, zones.size());
        if (r.ok)
            return true;
    }
    *this = {};
    return false;
}

bool SculptTable::Save(const fs::path& p) const
{
    ByteWriter w;
    w.Raw(kTableMagic, 4);
    w.U32(kVersion);
    w.Str(stamp);
    w.U32(static_cast<u32>(zones.size()));
    for (const SculptZone& z : zones) {
        w.U32(z.pack);
        w.U32(z.car);
        w.U32(z.start);
        w.U32(static_cast<u32>(z.shows.size()));
        for (const auto& [file, mark] : z.shows) {
            w.U32(file);
            w.U32(mark);
        }
    }
    WriteSculptParts(w, parts);
    return WriteWholeFile(p, w.out);
}

bool MakeSculpt(const Bundle& car, const std::vector<std::pair<std::string, fs::path>>& zones, SculptFile& out, std::string* why)
{
    auto fail = [&](const std::string& text) {
        if (why)
            *why = text;
        return false;
    };
    out = {};
    std::map<u32, SculptPart> parts;
    for (const auto& [name, path] : zones) {
        Bundle pulled;
        std::string problem;
        if (!pulled.Load(path, &problem))
            return fail(Fmt("%s: %s: %s", name.c_str(), path.u8string().c_str(), problem.c_str()));
        const u16 zone = static_cast<u16>(out.zones.size());
        size_t points = 0;
        for (const Resource& r : car.res) {
            const Resource* other = r.type == kRenderableType ? pulled.Find(r.id) : nullptr;
            if (!other || (r.Block(1) == other->Block(1)))
                continue;
            const u32 id = static_cast<u32>(r.id);
            std::vector<Mesh> a, b;
            if (!ReadMeshes(r, a) || !ReadMeshes(*other, b))
                return fail(Fmt("%s: mesh %02X_%02X_%02X_%02X can't be read", name.c_str(), id & 255, id >> 8 & 255, id >> 16 & 255, id >> 24));
            const Bytes &from = r.Block(1), &to = other->Block(1);
            SculptPart part;
            part.id = id;
            for (const Mesh& m : a)
                part.meshes.push_back({m.count, m.stride, TurnOffset(from, m)});
            bool same = a.size() == b.size();
            for (size_t k = 0; same && k < a.size(); ++k) {
                SculptPull pull;
                pull.zone = zone;
                pull.mesh = static_cast<u16>(k);
                same = Compare(from, a[k], part.meshes[k].turn, to, b[k], pull.points);
                if (!pull.points.empty())
                    part.pulls.push_back(std::move(pull));
            }
            if (!same)
                return fail(Fmt("%s: mesh %02X_%02X_%02X_%02X doesn't have the same points or faces as the car's. Only move points, and export both "
                                "the same way", name.c_str(), id & 255, id >> 8 & 255, id >> 16 & 255, id >> 24));
            // Two exports can have slightly different lighting on a point without the zone doing anything, so at
            // least one point has to move.
            const bool moves = std::any_of(part.pulls.begin(), part.pulls.end(), [](const SculptPull& pull) {
                return std::any_of(pull.points.begin(), pull.points.end(), [](const SculptPoint& p) { return p.move[0] || p.move[1] || p.move[2]; });
            });
            if (!moves)
                continue;
            for (const SculptPull& pull : part.pulls)
                points += pull.points.size();
            SculptPart& known = parts.emplace(id, SculptPart{id, part.meshes, {}}).first->second;
            std::move(part.pulls.begin(), part.pulls.end(), std::back_inserter(known.pulls));
        }
        if (!points)
            return fail(Fmt("%s: nothing in %s has a different shape than the car", name.c_str(), path.u8string().c_str()));
        Log("  %s: %zu points move", name.c_str(), points);
        out.zones.push_back(name);
    }
    for (auto& [id, part] : parts)
        out.parts.push_back(std::move(part));
    return !out.zones.empty() || fail("no zones");
}

int MarkSculpt(Bundle& car, const SculptFile& file, u32 vehicle, u32 carNumber, const std::vector<u32>& zones, SculptTable& table)
{
    int marked = 0;
    for (const SculptPart& p : file.parts)
        for (Resource& r : car.res) {
            if (r.type != kRenderableType || static_cast<u32>(r.id) != p.id)
                continue;
            std::vector<Mesh> meshes;
            bool fits = ReadMeshes(r, meshes) && meshes.size() == p.meshes.size() && table.parts.size() < kMaxMarks;
            for (size_t k = 0; fits && k < meshes.size(); ++k)
                fits = meshes[k].count == p.meshes[k].vertices && meshes[k].stride == p.meshes[k].stride;
            if (!fits) {
                Log("    Autosculpt: mesh %02X_%02X_%02X_%02X isn't the one the .sculpt file was made for", p.id & 255, p.id >> 8 & 255,
                    p.id >> 16 & 255, p.id >> 24);
                continue;
            }
            SculptPart part = p;
            part.id = carNumber;
            const u16 model = ModelMark(car, p.id);
            for (SculptPull& pull : part.pulls) {
                pull.zone = static_cast<u16>(zones[pull.zone]);
                table.zones[pull.zone].shows.insert({vehicle, model});
            }
            // if a kit's mesh is the same as the car's it keeps its mark, so they stay one resource
            size_t n = 0;
            while (n < table.parts.size() && !Same(table.parts[n], part))
                ++n;
            if (n == table.parts.size())
                table.parts.push_back(std::move(part));
            Bytes head = r.Block(0);
            WrU16(head, kSculptMark, static_cast<u16>(n + 1));
            r.SetBlock(0, std::move(head));
            ++marked;
        }
    return marked;
}
