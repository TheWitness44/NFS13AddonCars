#include "rims.hpp"

#include <algorithm>
#include <cmath>

#include "carmesh.hpp"
#include "genesys.hpp"
#include "logo.hpp"
#include "stance.hpp"

namespace {

constexpr u32 kTexture = 1, kModel = 0x51;
// the graphics spec: +0x0C the wheel records, +0x13 how many
constexpr size_t kWheels = 0x0C, kWheelCount = 0x13;
// A record: its position (4 floats, and the third one is forward), +0x78 the list of its models, +0x7C a bit for each
// one that turns, +0x80 u16 how many.
constexpr size_t kWheelRecord = 0x90, kWheelModels = 0x78, kWheelTurns = 0x7C, kWheelModelCount = 0x80;
constexpr u32 kTurnBits = 32, kMostModels = 255;   // the bits start over at the 33rd model, and a byte counts the models
constexpr float kHub = 0.05f;   // calipers are at least this far from the axle

struct Wheel {
    size_t record;
    u32 axle;                  // 0 front, 1 rear
    u32 turns;
    std::vector<u64> models;   // 0: nothing in this spot
    u32 patchFlag = 0;         // how the import table marks a spot in the list
};

bool ReadWheels(const Resource& spec, std::vector<Wheel>& out)
{
    const Bytes& b = spec.Block(0);
    if (b.size() < 0x20)
        return false;
    const u32 at = RdU32(b, kWheels), count = b[kWheelCount];
    std::map<u32, Import> imports;
    for (const Import& i : spec.Imports())
        imports[i.patch & 0x7FFFFFFF] = i;
    for (u32 k = 0; k < count; ++k) {
        Wheel w;
        w.record = at + kWheelRecord * k;
        if (w.record + kWheelRecord > b.size())
            return false;
        w.axle = RdF32(b, w.record + 8) > 0 ? 0 : 1;
        w.turns = RdU32(b, w.record + kWheelTurns);
        const u32 list = RdU32(b, w.record + kWheelModels), n = RdU16(b, w.record + kWheelModelCount);
        if (list + 4ull * n > b.size() || n < 2 || n >= kTurnBits)
            return false;
        for (u32 j = 0; j < n; ++j) {
            const auto i = imports.find(list + 4 * j);
            w.models.push_back(i == imports.end() ? 0 : i->second.id);
            if (i != imports.end())
                w.patchFlag = i->second.patch & 0x80000000;
        }
        out.push_back(std::move(w));
    }
    return !out.empty();
}

// a model's meshes, closest first
std::vector<const Resource*> Meshes(const Bundle& car, const Resource& model)
{
    auto imports = model.Imports();
    std::sort(imports.begin(), imports.end(), [](const Import& a, const Import& b) { return (a.patch & 0x7FFFFFFF) < (b.patch & 0x7FFFFFFF); });
    std::vector<const Resource*> out;
    for (const Import& i : imports)
        if (const Resource* r = car.Find(i.id); r && r->type == kRenderableType && std::find(out.begin(), out.end(), r) == out.end())
            out.push_back(r);
    return out;
}

WheelExtent Reach(const Bytes& data, const Mesh& m)
{
    WheelExtent e;
    for (u32 v = 0; v < m.count; ++v) {
        const auto p = ReadPoint(data, m, v);
        const float r = std::hypot(p[1], p[2]);
        e.Add({r, r, p[0], p[0]});
    }
    return e;
}

// finds what a mesh has on each ring of an outline: far(x, x before)
template <class Far>
void Trace(const Bytes& data, const Mesh& m, WheelOutline& outline, const Far& far)
{
    for (const auto& t : ReadTriangles(data, m)) {
        const std::array<float, 3> p[3] = {ReadPoint(data, m, t[0]), ReadPoint(data, m, t[1]), ReadPoint(data, m, t[2])};
        float longest = 0;
        for (int k = 0; k < 3; ++k)
            longest = std::max(longest, std::hypot(p[k][1] - p[(k + 1) % 3][1], p[k][2] - p[(k + 1) % 3][2]));
        const int n = 1 + static_cast<int>(longest / (kRing / 2));
        for (int i = 0; i <= n; ++i)
            for (int j = 0; i + j <= n; ++j) {
                float q[3];
                for (int c = 0; c < 3; ++c)
                    q[c] = p[0][c] + (p[1][c] - p[0][c]) * i / n + (p[2][c] - p[0][c]) * j / n;
                if (const size_t ring = static_cast<size_t>(std::hypot(q[1], q[2]) / kRing); ring < kRings)
                    outline[ring] = far(q[0], outline[ring]);
            }
    }
}

u64 Material(const Resource& r, const Mesh& m)
{
    for (const Import& i : r.Imports())
        if ((i.patch & 0x7FFFFFFF) == m.header + 0x20)
            return i.id;
    return 0;
}

bool IsDisc(const WheelExtent& mesh, u64 material, const WheelShape& shape)
{
    return mesh.out <= shape.caliper * 1.02f && mesh.out > shape.caliper * 0.6f && !shape.metals.count(material);
}

enum class Part { Tyre, Rim, Disc, Other };

// works out what each of the wheel's models is, and what the wheel is like
bool Look(const Bundle& car, const Wheel& w, std::vector<Part>& parts, WheelShape& shape)
{
    std::vector<std::vector<WheelExtent>> meshes(w.models.size());
    std::vector<std::vector<u64>> materials(w.models.size());
    std::vector<std::pair<const Resource*, std::vector<Mesh>>> nearest;
    shape.brakes.fill(-1e9f);
    shape.spokes.fill(1e9f);
    for (size_t j = 0; j < w.models.size(); ++j) {
        const Resource* model = w.models[j] ? car.Find(w.models[j]) : nullptr;
        const auto near = model && model->type == kModel ? Meshes(car, *model) : std::vector<const Resource*>();
        std::vector<Mesh> list;
        if (near.empty() || !ReadMeshes(*near.front(), list))
            return false;
        for (const Mesh& m : list) {
            meshes[j].push_back(Reach(near.front()->Block(1), m));
            materials[j].push_back(Material(*near.front(), m));
        }
        nearest.push_back({near.front(), std::move(list)});
    }
    const auto turns = [&](size_t j) { return (w.turns >> j & 1) != 0; };
    parts.assign(w.models.size(), Part::Rim);
    parts[0] = Part::Tyre;
    for (size_t j = 1; j < parts.size(); ++j) {
        WheelExtent all;
        for (const auto& m : meshes[j])
            all.Add(m);
        if (!turns(j) && all.in > kHub) {
            parts[j] = Part::Other;
            shape.caliper = std::max(shape.caliper, all.out);
        }
    }
    const auto disc = [&](size_t j, size_t k) { return IsDisc(meshes[j][k], materials[j][k], shape); };
    for (size_t j = 1; j < parts.size(); ++j)
        for (size_t k = 0; k < meshes[j].size(); ++k)
            if (parts[j] != Part::Other && meshes[j][k].out > shape.caliper * 1.02f)
                shape.metals.insert(materials[j][k]);
    // if a model has no disc, then whatever it shows from far away isn't one either
    std::set<u64> discs, afar;
    for (size_t j = 1; j < parts.size(); ++j) {
        if (parts[j] == Part::Other)
            continue;
        bool any = false;
        for (size_t k = 0; k < meshes[j].size(); ++k)
            if (disc(j, k)) {
                discs.insert(materials[j][k]);
                any = true;
            }
        for (const Resource* far : any ? std::vector<const Resource*>() : Meshes(car, *car.Find(w.models[j]))) {
            std::vector<Mesh> list;
            if (ReadMeshes(*far, list))
                for (const Mesh& m : list)
                    afar.insert(Material(*far, m));
        }
    }
    for (const u64 material : afar)
        if (!discs.count(material))
            shape.metals.insert(material);
    for (size_t j = 1; j < parts.size(); ++j) {
        if (parts[j] == Part::Other)
            continue;
        const auto widest = std::max_element(meshes[j].begin(), meshes[j].end(), [](const auto& a, const auto& b) { return a.out < b.out; });
        if (disc(j, widest - meshes[j].begin())) {
            parts[j] = Part::Disc;
            shape.ownDisc = true;
        }
        for (size_t k = 0; k < meshes[j].size(); ++k)
            (disc(j, k) ? shape.disc : shape.rim).Add(meshes[j][k]);
    }
    for (size_t j = 1; j < parts.size(); ++j)
        for (size_t k = 0; k < meshes[j].size(); ++k) {
            const Bytes& data = nearest[j].first->Block(1);
            const Mesh& m = nearest[j].second[k];
            if (parts[j] == Part::Other || disc(j, k))
                Trace(data, m, shape.brakes, [](float a, float b) { return std::max(a, b); });
            else
                Trace(data, m, shape.spokes, [](float a, float b) { return std::min(a, b); });
        }
    return !shape.rim.Empty() && shape.rim.out > 0.1f && shape.rim.front - shape.rim.back > 0.05f;
}

// draws a rim straight from the side and lit from above, at the size of the menu's pictures
Bytes Picture(const std::vector<const Resource*>& meshes, const WheelShape& shape)
{
    constexpr int kFine = 3, kW = kThumbW * kFine, kH = kThumbH * kFine;
    std::vector<float> depth(kW * kH, -1e9f), light(kW * kH, 0.0f);
    const float scale = kH * 0.485f / shape.rim.out;
    for (const Resource* r : meshes) {
        std::vector<Mesh> list;
        if (!ReadMeshes(*r, list))
            continue;
        const Bytes& data = r->Block(1);
        for (const Mesh& m : list) {
            const float shade = IsDisc(Reach(data, m), Material(*r, m), shape) ? 0.45f : 1.0f;
            for (const auto& t : ReadTriangles(data, m)) {
                std::array<std::array<float, 3>, 3> p, s;
                for (int k = 0; k < 3; ++k) {
                    p[k] = ReadPoint(data, m, t[k]);
                    s[k] = {kW * 0.5f + p[k][1] * scale, kH * 0.5f - p[k][2] * scale, p[k][0]};
                }
                float a[3], b[3];
                for (int c = 0; c < 3; ++c) {
                    a[c] = p[1][c] - p[0][c];
                    b[c] = p[2][c] - p[0][c];
                }
                const float n[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
                const float length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                const float area = (s[1][0] - s[0][0]) * (s[2][1] - s[0][1]) - (s[2][0] - s[0][0]) * (s[1][1] - s[0][1]);
                if (length < 1e-12f || std::abs(area) < 1e-6f)
                    continue;
                const float lit = shade * (0.18f + 0.82f * std::abs(n[0] * 0.744f + n[1] * -0.447f + n[2] * 0.496f) / length);
                const auto span = [&](int c, int most) {
                    const auto [lo, hi] = std::minmax({s[0][c], s[1][c], s[2][c]});
                    return std::pair<int, int>(std::max(0, static_cast<int>(std::floor(lo))), std::min(most, static_cast<int>(std::ceil(hi)) + 1));
                };
                const auto [x0, x1] = span(0, kW);
                const auto [y0, y1] = span(1, kH);
                for (int y = y0; y < y1; ++y)
                    for (int x = x0; x < x1; ++x) {
                        const float px = x + 0.5f, py = y + 0.5f;
                        const float u = ((px - s[0][0]) * (s[2][1] - s[0][1]) - (s[2][0] - s[0][0]) * (py - s[0][1])) / area;
                        const float v = ((s[1][0] - s[0][0]) * (py - s[0][1]) - (px - s[0][0]) * (s[1][1] - s[0][1])) / area;
                        if (u < 0 || v < 0 || u + v > 1)
                            continue;
                        const float z = s[0][2] + u * (s[1][2] - s[0][2]) + v * (s[2][2] - s[0][2]);
                        if (float& d = depth[y * kW + x]; z > d) {
                            d = z;
                            light[y * kW + x] = lit;
                        }
                    }
            }
        }
    }
    Bytes out(static_cast<size_t>(kThumbW) * kThumbH * 4, 0);
    for (int y = 0; y < kThumbH; ++y)
        for (int x = 0; x < kThumbW; ++x) {
            float sum = 0;
            int covered = 0;
            for (int k = 0; k < kFine * kFine; ++k) {
                const size_t at = static_cast<size_t>(y * kFine + k / kFine) * kW + x * kFine + k % kFine;
                covered += depth[at] > -1e8f;
                sum += light[at];
            }
            if (!covered)
                continue;
            u8* p = out.data() + (static_cast<size_t>(y) * kThumbW + x) * 4;
            p[0] = p[1] = p[2] = static_cast<u8>(std::clamp(sum / covered, 0.0f, 1.0f) * 255);
            p[3] = static_cast<u8>(255 * covered / (kFine * kFine));
        }
    return out;
}

// finds the first wheel on each axle. If the file only has one axle, it isn't a car
bool Axles(const std::vector<Wheel>& wheels, std::array<const Wheel*, 2>& out)
{
    for (const Wheel& w : wheels)
        if (!out[w.axle])
            out[w.axle] = &w;
    return out[0] && out[1];
}

// scales by one factor away from the axle, and from one range to another along it
struct Fit {
    float wide, along, from, to;
    static Fit Between(const WheelExtent& was, const WheelExtent& now)
    {
        const float depth = was.front - was.back;
        return {now.out / was.out, depth > 0 ? (now.front - now.back) / depth : 1, was.back, now.back};
    }
};

// How far the middle of a rim has to move out, so it clears the new wheel's brakes as well as it did its old ones, up
// to 3 mm. If it's still too close at 3 cm we leave it, because a rim that far out of the tire looks worse.
float Clearance(const WheelShape& was, const WheelShape& now, const Fit& fit)
{
    const float front = *std::max_element(was.brakes.begin() + 7, was.brakes.end());
    float out = 0;
    for (size_t ring = 7; ring < kRings && ring * kRing < now.caliper; ++ring) {   // the hub goes through the disc
        const size_t from = static_cast<size_t>((ring + 0.5f) / fit.wide);
        if (from >= kRings || now.brakes[ring] < -1 || was.spokes[from] > 1)
            continue;
        const float spokes = (was.spokes[from] - fit.from) * fit.along + fit.to;
        const float before = was.spokes[from] - (was.brakes[from] < -1 ? front : was.brakes[from]);
        if (before > -0.005f)   // otherwise this is the barrel, which goes around the brakes
            out = std::max(out, std::min(0.003f, before) - (spokes - now.brakes[ring]));
    }
    return std::min(out, 0.03f);
}

// takes a rim's mesh that was made for a different wheel and fits it to this one
Resource Fitted(const Resource& r, const WheelShape& was, const WheelShape& now)
{
    std::vector<Mesh> list;
    if (!ReadMeshes(r, list))
        return r;
    Resource out = r;
    Bytes head = r.Block(0), data = r.Block(1);
    const Fit rim = Fit::Between(was.rim, now.rim);
    const float clear = Clearance(was, now, rim), edge = now.rim.out * 0.93f;
    std::array<float, 3> lo = {1e9f, 1e9f, 1e9f}, hi = {-1e9f, -1e9f, -1e9f};
    for (const Mesh& m : list) {
        Fit fit = rim;
        bool spokes = true;
        if (const WheelExtent e = Reach(data, m); IsDisc(e, Material(r, m), was)) {
            spokes = false;
            if (now.ownDisc)   // we keep the car's disc, so this one shrinks to a point in the middle of the wheel
                fit = {0, 0, 0, (now.rim.back + now.rim.front) / 2};
            else if (!now.disc.Empty() && !was.disc.Empty())
                fit = Fit::Between(was.disc, now.disc);
        }
        const float factor[3] = {fit.along, fit.wide, fit.wide}, offset[3] = {fit.to - fit.from * fit.along, 0, 0};
        const auto small = [](float v) { return static_cast<u16>(static_cast<i16>(std::clamp(std::lround(v), -32767l, 32767l))); };
        for (u32 v = 0; v < m.count; ++v) {
            const auto p = ReadPoint(data, m, v);
            // moves all of it out as far as the caliper goes, then less and less towards the edge
            const float at = std::hypot(p[1], p[2]) * fit.wide;
            const float share = spokes && clear > 0 ? std::clamp((edge - at) / std::max(edge - now.caliper, 0.01f), 0.0f, 1.0f) : 0;
            for (int c = 0; c < 3; ++c) {
                const float q = p[c] * factor[c] + offset[c] + (c ? 0 : share * clear);
                WrU16(data, m.vertices + static_cast<size_t>(m.stride) * v + 2 * c, small(q / kMeshUnit));
                lo[c] = std::min(lo[c], q);
                hi[c] = std::max(hi[c], q);
            }
        }
        // the box around it: its middle (x, z, y, and the word after x is the unit), and half its sizes with a margin
        // of 13
        const u16 unit = RdU16(head, m.header + 2);
        const float units = 16384.0f / static_cast<float>(1 << ((unit - 0x4000) / 0x80 & 7));
        constexpr int kAxis[4] = {0, -1, 2, 1};
        for (int k = 0; k < 4; ++k)
            if (const int c = kAxis[k]; c >= 0) {
                const float mid = static_cast<i16>(RdU16(head, m.header + 2 * k)) / units;
                WrU16(head, m.header + 2 * k, small((mid * factor[c] + offset[c]) * units));
            }
        const float most = std::max({fit.wide, fit.along, 0.0f}), more = spokes ? clear * 128 : 0;
        for (int k = 0; k < 3; ++k) {
            u8& size = head[m.header + 8 + k];
            size = static_cast<u8>(std::min(255.0f, std::ceil(std::max(0, size - 13) * most + more) + 13));
        }
    }
    float radius = 0;
    for (int c = 0; c < 3; ++c) {
        WrF32(head, 4 * c, (lo[c] + hi[c]) / 2);
        radius += (hi[c] - lo[c]) * (hi[c] - lo[c]) / 4;
    }
    WrF32(head, 12, std::sqrt(radius));
    out.SetBlock(0, std::move(head));
    out.SetBlock(1, std::move(data));
    return out;
}

bool Fail(std::string* why, const char* what)
{
    if (why)
        *why = what;
    return false;
}

}  // namespace

void WheelExtent::Add(const WheelExtent& e)
{
    in = std::min(in, e.in);
    out = std::max(out, e.out);
    back = std::min(back, e.back);
    front = std::max(front, e.front);
}

void GiveNumber(Resource& r, u64 id)
{
    const u32 was = static_cast<u32>(r.id), now = static_cast<u32>(id);
    Bytes body = r.Block(0);
    const size_t from = r.impCount ? r.impOff : 0, to = r.impCount ? r.impOff + 16ull * r.impCount : 0;
    bool changed = false;
    for (size_t at = 0; at + 4 <= body.size(); at += 4)
        if ((at < from || at >= to) && RdU32(body, at) == was) {
            WrU32(body, at, now);
            changed = true;
        }
    if (changed)
        r.SetBlock(0, std::move(body));
    r.id = id;
}

bool ReadRims(const Bundle& car, u64 spec, RimSet& out, std::string* why)
{
    const Resource* r = car.Find(spec);
    std::vector<Wheel> wheels;
    std::array<const Wheel*, 2> axles = {};
    if (!r || !ReadWheels(*r, wheels) || !Axles(wheels, axles))
        return Fail(why, "its wheels aren't set up like the vanilla cars' are");
    std::vector<const Resource*> todo;
    std::set<u64> seen;
    const auto uses = [&](const Resource& user) {
        for (const Import& i : user.Imports())
            if (const Resource* used = car.Find(i.id); used && used->type != kRenderableType && seen.insert(i.id).second)
                todo.push_back(used);
    };
    std::vector<const Resource*> shown;
    for (u32 axle = 0; axle < 2; ++axle) {
        std::vector<Part> parts;
        if (!Look(car, *axles[axle], parts, out.wheels[axle]))
            return Fail(why, "there's no way to tell its rims from the rest of the wheels");
        for (size_t j = 0; j < parts.size(); ++j) {
            if (parts[j] != Part::Rim && parts[j] != Part::Disc)
                continue;
            RimSet::Model m;
            m.model = *car.Find(axles[axle]->models[j]);
            for (const Resource* mesh : Meshes(car, m.model)) {
                m.meshes.push_back(*mesh);
                uses(*mesh);
            }
            if (!axle)
                shown.push_back(car.Find(m.meshes.front().id));
            out.rims[axle].push_back(std::move(m));
        }
    }
    for (size_t k = 0; k < todo.size(); ++k) {   // this list grows while we go through it
        const Resource* used = todo[k];
        uses(*used);
        (used->type == kTexture ? out.textures : out.materials).push_back(*used);
    }
    out.picture = Picture(shown, out.wheels[0]);
    return true;
}

bool MarkOwnRims(Bundle& car, u64 spec, u16 mark, RimFit& out, std::string* why)
{
    const Resource* r = car.Find(spec);
    std::vector<Wheel> wheels;
    std::array<const Wheel*, 2> axles = {};
    if (!r || !ReadWheels(*r, wheels) || !Axles(wheels, axles))
        return Fail(why, "its wheels aren't set up like the vanilla cars' are");
    std::set<u64> rims, others;
    std::vector<const Resource*> shown;
    for (const Wheel& w : wheels) {
        std::vector<Part> parts;
        WheelShape shape;
        if (!Look(car, w, parts, shape))
            return Fail(why, "there's no way to tell its rims from the rest of the wheels");
        for (size_t j = 0; j < parts.size(); ++j) {
            (parts[j] == Part::Rim ? rims : others).insert(w.models[j]);
            if (&w == axles[0] && parts[j] == Part::Rim)
                shown.push_back(Meshes(car, *car.Find(w.models[j])).front());
        }
        if (&w == axles[w.axle])
            out.wheels[w.axle] = shape;
    }
    if (std::any_of(rims.begin(), rims.end(), [&](u64 id) { return others.count(id) || car.Find(id)->Block(0).size() < kModelMark + 2; }))
        return Fail(why, "its rims are in the same models as the rest of the wheels");
    out.picture = Picture(shown, out.wheels[0]);
    for (const u64 id : rims) {
        Resource* model = car.Find(id);
        Bytes body = model->Block(0);
        WrU16(body, kModelMark, mark);
        model->SetBlock(0, std::move(body));
    }
    return true;
}

bool MarkCar(Bundle& car, u64 spec, u32 number, std::string* why)
{
    Resource* r = car.Find(spec);
    std::vector<Wheel> wheels;
    std::array<const Wheel*, 2> axles = {};
    if (!r || !ReadWheels(*r, wheels) || !Axles(wheels, axles))
        return Fail(why, "its wheels aren't set up like the vanilla cars' are");
    Bytes body = r->Block(0);
    if (RdU32(body, kSpecCar) || RdU32(body, kSpecTyres))
        return Fail(why, "its graphics record isn't laid out like the vanilla cars' are");
    for (size_t axle = 0; axle < 2; ++axle) {
        Tyre tyre;
        const Resource* model = car.Find(axles[axle]->models[0]);   // the others are inside of it
        const auto near = model ? Meshes(car, *model) : std::vector<const Resource*>();
        std::vector<Mesh> list;
        if (near.empty() || !ReadMeshes(*near.front(), list))
            return Fail(why, "its tires can't be read");
        const Bytes& data = near.front()->Block(1);
        for (const Mesh& m : list)
            tyre.radius = std::max(tyre.radius, Reach(data, m).out);
        for (const Mesh& m : list)
            for (u32 v = 0; v < m.count; ++v)
                if (const auto p = ReadPoint(data, m, v); std::hypot(p[1], p[2]) > 0.99f * tyre.radius)   // the tread
                    tyre.edge = std::max(tyre.edge, -p[0]);
        const auto byte = [](float metres) { return static_cast<u8>(std::clamp(std::lround(metres / kTyreUnit), 0l, 255l)); };
        body[kSpecTyres + 2 * axle] = byte(tyre.radius);
        body[kSpecTyres + 2 * axle + 1] = byte(tyre.edge);
    }
    WrU32(body, kSpecCar, number);
    r->SetBlock(0, std::move(body));
    return true;
}

bool AddRims(Bundle& car, u64 spec, const RimFit& fit, const std::vector<const RimSet*>& sets, u16 firstMark,
             const std::function<u64(const Resource&)>& number, std::string* why)
{
    std::vector<Wheel> wheels;
    Resource* specRes = car.Find(spec);
    if (!specRes || !ReadWheels(*specRes, wheels) || specRes->impOff + 16ull * specRes->impCount > specRes->Block(0).size())
        return Fail(why, "its wheels aren't set up like the vanilla cars' are");
    const auto add = [&](const Resource& r) {
        if (!car.Find(r.id))
            car.res.push_back(r);
    };
    // the models of each set for both axles, and which options they're for
    std::array<std::vector<u64>, 2> models;
    for (size_t k = 0; k < sets.size(); ++k)
        for (u32 axle = 0; axle < 2; ++axle)
            for (const RimSet::Model& m : sets[k]->rims[axle]) {
                std::unordered_map<u64, u64> now;
                for (const Resource& mesh : m.meshes) {
                    Resource r = Fitted(mesh, sets[k]->wheels[axle], fit.wheels[axle]);
                    GiveNumber(r, now[mesh.id] = number(r));
                    add(r);
                }
                Resource model = m.model;
                model.RemapImports(now);
                Bytes body = model.Block(0);
                WrU16(body, kModelMark, static_cast<u16>(firstMark + k));
                model.SetBlock(0, std::move(body));
                GiveNumber(model, number(model));
                add(model);
                models[axle].push_back(model.id);
            }
    for (const RimSet* s : sets)
        for (const Resource& r : s->materials)
            add(r);

    // the longer lists go after the spec's data
    specRes = car.Find(spec);   // adding things moved it
    const Bytes& was = specRes->Block(0);
    Bytes body(was.begin(), was.begin() + (specRes->impCount ? specRes->impOff : was.size()));
    std::vector<Import> imports = specRes->Imports();
    for (const Wheel& w : wheels) {
        while (body.size() % 16)
            body.push_back(0);
        const u32 list = static_cast<u32>(body.size()), wasList = RdU32(body, w.record + kWheelModels);
        const u32 own = static_cast<u32>(w.models.size());
        u32 turns = w.turns;
        std::vector<u64> all = w.models;
        for (const u64 id : models[w.axle]) {
            // leave a spot empty if its bit is for a model that doesn't turn
            while (all.size() % kTurnBits < own && !(w.turns >> all.size() % kTurnBits & 1))
                all.push_back(0);
            turns |= 1u << all.size() % kTurnBits;
            all.push_back(id);
        }
        if (all.size() > kMostModels)
            return Fail(why, "too many rims");
        for (Import& i : imports)
            if (const u32 at = i.patch & 0x7FFFFFFF; at >= wasList && at < wasList + 4 * own)
                i.patch = w.patchFlag | (list + at - wasList);
        for (u32 j = own; j < all.size(); ++j)
            if (all[j])
                imports.push_back({all[j], w.patchFlag | (list + 4 * j), 0});
        for (u32 j = 0; j < all.size(); ++j)   // the loader fills in the pointers
            for (int c = 0; c < 4; ++c)
                body.push_back(j < own ? body[wasList + 4 * j + c] : 0);
        WrU32(body, w.record + kWheelModels, list);
        WrU32(body, w.record + kWheelTurns, turns);
        WrU16(body, w.record + kWheelModelCount, static_cast<u16>(all.size()));
    }
    SetBody(*specRes, std::move(body), imports);
    return true;
}
