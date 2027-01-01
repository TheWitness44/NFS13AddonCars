#include "damagewire.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <thread>

#include "carmesh.hpp"
#include "damage.hpp"

namespace {

using Vec = std::array<float, 3>;

Vec operator+(const Vec& a, const Vec& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Vec operator-(const Vec& a, const Vec& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec operator*(const Vec& a, float s) { return {a[0] * s, a[1] * s, a[2] * s}; }
float Dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec Cross(const Vec& a, const Vec& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
float Length(const Vec& a) { return std::sqrt(Dot(a, a)); }
Vec Unit(const Vec& a) { return a * (1 / std::max(Length(a), 1e-12f)); }

template <class F>
void Parallel(size_t n, F f)   // f(from, to) on ranges of 0..n
{
    const size_t threads = std::clamp<size_t>(std::thread::hardware_concurrency(), 1, 8), step = n / threads + 1;
    std::vector<std::thread> pool;
    for (size_t at = 0; at < n; at += step)
        pool.emplace_back(f, at, std::min(n, at + step));
    for (std::thread& t : pool)
        t.join();
}

class Groups {   // groups things that are connected, by their lowest number
public:
    explicit Groups(size_t n) : up_(n) { std::iota(up_.begin(), up_.end(), 0); }
    u32 Of(u32 a)
    {
        while (up_[a] != a)
            a = up_[a] = up_[up_[a]];
        return a;
    }
    void Join(u32 a, u32 b)
    {
        a = Of(a);
        b = Of(b);
        up_[std::max(a, b)] = std::min(a, b);
    }

private:
    std::vector<u32> up_;
};

struct Near {
    float distance;
    u32 point;
};

class PointTree {
public:
    void Add(const Vec& p, u32 tag)
    {
        for (int c = 0; c < 3; ++c) {
            lo_[c] = std::min(lo_[c], p[c]);
            hi_[c] = std::max(hi_[c], p[c]);
        }
        nodes_.push_back({p, tag, 0});
    }
    void Build() { Split(0, nodes_.size()); }

    // no point is closer than this
    float AtLeast(const Vec& at) const
    {
        Vec d;
        for (int c = 0; c < 3; ++c)
            d[c] = std::max({lo_[c] - at[c], at[c] - hi_[c], 0.f});
        return Length(d);
    }

    // the tags of the closest points, closest first. Returns how many
    template <size_t N>
    size_t Nearest(const Vec& at, std::array<Near, N>& out) const
    {
        size_t n = 0;
        Search(0, nodes_.size(), at, out, n);
        for (size_t k = 0; k < n; ++k)
            out[k].distance = std::sqrt(out[k].distance);
        return n;
    }

private:
    struct Node {
        Vec p;
        u32 tag;
        u32 axis;
    };

    void Split(size_t from, size_t to)
    {
        if (to - from < 2)
            return;
        Vec lo = nodes_[from].p, hi = lo;
        for (size_t k = from; k < to; ++k)
            for (int c = 0; c < 3; ++c) {
                lo[c] = std::min(lo[c], nodes_[k].p[c]);
                hi[c] = std::max(hi[c], nodes_[k].p[c]);
            }
        const Vec size = hi - lo;
        const u32 axis = static_cast<u32>(std::max_element(size.begin(), size.end()) - size.begin());
        const size_t mid = (from + to) / 2;
        std::nth_element(nodes_.begin() + from, nodes_.begin() + mid, nodes_.begin() + to,
                         [axis](const Node& a, const Node& b) { return a.p[axis] < b.p[axis]; });
        nodes_[mid].axis = axis;
        Split(from, mid);
        Split(mid + 1, to);
    }

    template <size_t N>
    void Search(size_t from, size_t to, const Vec& at, std::array<Near, N>& out, size_t& n) const
    {
        if (from >= to)
            return;
        const size_t mid = (from + to) / 2;
        const Node& node = nodes_[mid];
        const Vec d = at - node.p;
        const float distance = Dot(d, d), side = d[node.axis];
        if (n < N || distance < out[n - 1].distance) {
            size_t k = n < N ? n++ : N - 1;
            for (; k && out[k - 1].distance > distance; --k)
                out[k] = out[k - 1];
            out[k] = {distance, node.tag};
        }
        Search(side < 0 ? from : mid + 1, side < 0 ? mid : to, at, out, n);
        if (n < N || side * side < out[n - 1].distance)
            Search(side < 0 ? mid + 1 : from, side < 0 ? to : mid, at, out, n);
    }

    std::vector<Node> nodes_;
    Vec lo_ = {1e9f, 1e9f, 1e9f}, hi_ = {-1e9f, -1e9f, -1e9f};
};

// all the meshes in a model that have bones, treated as one
struct Body {
    struct Part {
        Mesh mesh;
        u32 number, bones, first;   // which mesh it is, where its vertices have their bones, and its first point
        u32 firstTri, tris;
    };
    std::vector<Part> parts;
    std::vector<Vec> points, normals;   // one normal per triangle
    std::vector<std::array<u32, 3>> tris;
    std::vector<float> areas;
    std::vector<u32> shaders;   // one per triangle
    Vec lo = {}, hi = {};

    Vec Middle(u32 t) const { return (points[tris[t][0]] + points[tris[t][1]] + points[tris[t][2]]) * (1 / 3.f); }
};

// the shader of a mesh's material, or the material itself if it's in another file
u32 ShaderOf(const Bundle& car, const std::vector<Import>& imports, const Mesh& m)
{
    for (const Import& imp : imports)
        if ((imp.patch & 0x7FFFFFFF) == m.header + 0x20) {
            const Resource* material = car.Find(imp.id);
            const std::vector<Import> own = material ? material->Imports() : std::vector<Import>();
            return static_cast<u32>(own.empty() ? imp.id : own[0].id);
        }
    return 0;
}

bool ReadBody(const Bundle& car, const Resource& r, size_t bones, Body& out)
{
    std::vector<Mesh> meshes;
    if (r.type != kRenderableType || !ReadMeshes(r, meshes))
        return false;
    const Bytes& data = r.Block(1);
    const std::vector<Import> imports = r.Imports();
    for (u32 k = 0; k < meshes.size(); ++k) {
        const Mesh& m = meshes[k];
        const u32 at = BonesOffset(data, m, bones), first = static_cast<u32>(out.points.size());
        if (!at)
            continue;
        const u32 firstTri = static_cast<u32>(out.tris.size()), shader = ShaderOf(car, imports, m);
        for (u32 v = 0; v < m.count; ++v)
            out.points.push_back(ReadPoint(data, m, v));
        for (const std::array<u32, 3>& t : ReadTriangles(data, m)) {
            const std::array<u32, 3> own = {t[0] + first, t[1] + first, t[2] + first};
            const Vec n = Cross(out.points[own[1]] - out.points[own[0]], out.points[own[2]] - out.points[own[0]]);
            out.tris.push_back(own);
            out.normals.push_back(Unit(n));
            out.areas.push_back(Length(n) / 2);
            out.shaders.push_back(shader);
        }
        out.parts.push_back({m, k, at, first, firstTri, static_cast<u32>(out.tris.size()) - firstTri});
    }
    if (out.tris.empty())
        return false;
    // how far it reaches without thin bits like an antenna. Only a thousandth of the surface is past each end
    constexpr float kSliver = 0.001f;
    std::vector<std::pair<float, float>> at(out.tris.size());   // a triangle's middle and its area
    const float all = std::accumulate(out.areas.begin(), out.areas.end(), 0.f);
    for (int c = 0; c < 3; ++c) {
        for (u32 t = 0; t < out.tris.size(); ++t)
            at[t] = {out.Middle(t)[c], out.areas[t]};
        std::sort(at.begin(), at.end());
        const auto end = [&](auto from) {
            for (float past = from->second; past < kSliver * all; past += from->second)
                ++from;
            return from->first;
        };
        out.lo[c] = end(at.begin());
        out.hi[c] = end(at.rbegin());
    }
    return true;
}

const Resource* Biggest(const Bundle& car, size_t bones, Body& out)
{
    const Resource* best = nullptr;
    for (const Resource& r : car.res) {
        Body body;
        if (ReadBody(car, r, bones, body) && body.points.size() > out.points.size()) {
            out = std::move(body);
            best = &r;
        }
    }
    return best;
}

// moves the stock car's points to where they'd be on a car with a different size
class Fit {
public:
    Fit(const Body& stock, const Body& car) : lo_(stock.lo), hi_(stock.hi), toLo_(car.lo), toHi_(car.hi) {}
    Vec operator()(Vec p) const
    {
        for (int c = 0; c < 2; ++c)
            p[c] = Line(p[c], lo_[c], hi_[c], toLo_[c], toHi_[c]);
        // they already match between the axles, since the wheels are the stock car's. Only the overhangs are
        // different
        if (p[2] < -kAxle)
            p[2] = Line(p[2], lo_[2], -kAxle, toLo_[2], -kAxle);
        else if (p[2] > kAxle)
            p[2] = Line(p[2], kAxle, hi_[2], kAxle, toHi_[2]);
        return p;
    }

private:
    static constexpr float kAxle = 1.2f;   // meters from the middle
    static float Line(float x, float a, float b, float toA, float toB) { return b - a < 1e-3f ? x : toA + (x - a) / (b - a) * (toB - toA); }
    Vec lo_, hi_, toLo_, toHi_;
};

// the stock car's surface: which piece is where, and the weights of its points
class Stock {
public:
    bool Load(const Bundle& stock, const DamageRig& rig)
    {
        const Resource* r = Biggest(stock, rig.parents.size(), body_);
        if (!r)
            return false;
        const Bytes& data = r->Block(1);
        Groups groups(rig.parents.size());   // bones that share points are on the same piece
        for (const Body::Part& part : body_.parts)
            for (u32 v = 0; v < part.mesh.count; ++v) {
                Hold h;
                std::memcpy(&h, data.data() + part.mesh.vertices + static_cast<size_t>(part.mesh.stride) * v + part.bones, sizeof h);
                holds_.push_back(h);
                int first = -1;
                for (int c = 0; c < 4; ++c)
                    if (h.weight[c]) {
                        first = first < 0 ? c : first;
                        groups.Join(h.bone[first], h.bone[c]);
                    }
            }
        std::set<u32> comeOff, swing, present;
        for (const auto& piece : rig.pieces)
            comeOff.insert(groups.Of(piece.first));
        for (const auto& joint : rig.joints)
            swing.insert(groups.Of(joint.first));
        for (const Hold& h : holds_)
            pieceOfPoint_.push_back(groups.Of(h.bone[std::max_element(h.weight, h.weight + 4) - h.weight]));
        for (const std::array<u32, 3>& t : body_.tris)
            pieceOfTri_.push_back(pieceOfPoint_[t[0]]);
        GatherShards(comeOff);
        present.insert(pieceOfTri_.begin(), pieceOfTri_.end());
        for (const u32 p : present)   // anything that doesn't come off or swing (like a steering wheel) counts as the
                                      // car itself
            if (!p || comeOff.count(p) || swing.count(p))
                pieces.push_back(p);
        hinged.resize(pieces.size());
        areas.resize(pieces.size());
        for (size_t k = 0; k < pieces.size(); ++k) {
            hinged[k] = pieces[k] && !comeOff.count(pieces[k]);
            for (size_t t = 0; t < pieceOfTri_.size(); ++t)
                areas[k] += pieceOfTri_[t] == pieces[k] ? body_.areas[t] : 0;
        }
        return !pieces.empty() && !pieces[0];
    }

    void FitTo(const Body& car)
    {
        const Fit fit(body_, car);
        surface_.assign(pieces.size(), {});
        points_.assign(pieces.size(), {});
        std::unordered_set<u64> taken;   // one sample every few millimeters is enough
        for (u32 t = 0; t < body_.tris.size(); ++t) {
            const size_t k = std::find(pieces.begin(), pieces.end(), pieceOfTri_[t]) - pieces.begin();
            if (k == pieces.size())
                continue;
            const Vec a = body_.points[body_.tris[t][0]], ab = body_.points[body_.tris[t][1]] - a, ac = body_.points[body_.tris[t][2]] - a;
            const float longest = std::max({Length(ab), Length(ac), Length(ac - ab)});
            const int n = std::clamp(static_cast<int>(std::ceil(longest / kSample)), 1, 40);
            const Vec& normal = body_.normals[t];
            const u32 faces = static_cast<u32>(std::max_element(normal.begin(), normal.end(), [](float x, float y) { return std::fabs(x) < std::fabs(y); }) -
                                               normal.begin());
            for (int i = 0; i < n; ++i)
                for (int j = 0; j < n - i; ++j) {
                    const Vec p = fit(a + ab * ((i + 1 / 3.f) / n) + ac * ((j + 1 / 3.f) / n));
                    u64 key = body_.shaders[t];
                    for (const float part : {p[0] / (kSample / 2), p[1] / (kSample / 2), p[2] / (kSample / 2), k * 3.f + faces})
                        key = (key ^ static_cast<u32>(static_cast<int>(std::floor(part)))) * 0x100000001B3ull;
                    if (!taken.insert(key).second)
                        continue;
                    surface_[k].any.Add(p, t);
                    surface_[k].by[body_.shaders[t]].Add(p, t);
                }
        }
        for (Surface& s : surface_) {
            s.any.Build();
            for (auto& tree : s.by)
                tree.second.Build();
        }
        for (u32 v = 0; v < holds_.size(); ++v) {
            const size_t k = std::find(pieces.begin(), pieces.end(), pieceOfPoint_[v]) - pieces.begin();
            if (k < pieces.size())
                points_[k].Add(fit(body_.points[v]), v);
        }
        for (PointTree& tree : points_)
            tree.Build();
    }

    // How much a place on the car doesn't look like this piece, in meters. If it's already way worse than the best
    // one, it doesn't have to be exact.
    float Cost(size_t piece, const Vec& at, const Vec& normal, u32 shader, float best) const
    {
        constexpr float kFarBeyond = 0.5f;
        const float atLeast = surface_[piece].any.AtLeast(at);
        if (atLeast > best + kFarBeyond)
            return atLeast;
        constexpr float kOtherShader = 0.10f;
        const auto it = surface_[piece].by.find(shader);
        const float any = Cost(surface_[piece].any, at, normal) + kOtherShader;
        return it == surface_[piece].by.end() ? any : std::min(any, Cost(it->second, at, normal));
    }

    // gets bones and weights from the piece's points around it
    void Weigh(size_t piece, const Vec& at, u8* out) const
    {
        constexpr float kSoft = 0.05f, kLeast = 0.03f;
        std::array<Near, 16> near;
        const size_t n = points_[piece].Nearest(at, near);
        std::array<float, 256> sum = {};
        for (size_t k = 0; k < n; ++k) {
            const float far = (near[k].distance - near[0].distance) / kSoft;
            const Hold& h = holds_[near[k].point];
            for (int c = 0; c < 4; ++c)
                sum[h.bone[c]] += std::exp(-far * far) * h.weight[c];
        }
        std::array<u8, 256> order;
        std::iota(order.begin(), order.end(), static_cast<u8>(0));
        std::partial_sort(order.begin(), order.begin() + 4, order.end(), [&](u8 a, u8 b) { return sum[a] != sum[b] ? sum[a] > sum[b] : a < b; });
        float total = 0;
        for (int c = 0; c < 4; ++c)
            total += sum[order[c]];
        float kept = 0;
        for (int c = 0; c < 4; ++c)
            kept += sum[order[c]] < kLeast * total ? 0 : sum[order[c]];
        int left = 255;
        for (int c = 3; c >= 0; --c) {
            const float s = sum[order[c]];
            const int w = !c ? left : s < kLeast * total ? 0 : static_cast<int>(std::lround(255 * s / kept));
            left -= w;
            out[c] = w ? order[c] : 0;
            out[4 + c] = static_cast<u8>(w);
        }
    }

    std::vector<u32> pieces;     // their lowest bones. The first one is the car itself
    std::vector<bool> hinged;    // swings, but never comes off
    std::vector<float> areas;

private:
    static constexpr float kSample = 0.015f;   // meters

    struct Hold {
        u8 bone[4], weight[4];
    };
    struct Surface {
        PointTree any;
        std::map<u32, PointTree> by;   // shader
    };

    float Cost(const PointTree& tree, const Vec& at, const Vec& normal) const
    {
        constexpr float kTurned = 0.05f;   // for a surface at a right angle
        std::array<Near, 6> near;
        const size_t n = tree.Nearest(at, near);
        float best = 1e9f;
        for (size_t k = 0; k < n; ++k)
            best = std::min(best, near[k].distance + kTurned * (1 - std::fabs(Dot(normal, body_.normals[near[k].point]))));
        return best;
    }

    // Stock windows and lenses break into shards, and some of those stay in the frame. Here the whole pane counts as
    // shards.
    void GatherShards(const std::set<u32>& comeOff)
    {
        constexpr float kBiggest = 1.5f, kClose = 0.06f;
        for (const u32 piece : comeOff) {
            std::map<u32, float> byShader;
            float all = 0, most = 0;
            for (size_t t = 0; t < pieceOfTri_.size(); ++t)
                if (pieceOfTri_[t] == piece) {
                    most = std::max(most, byShader[body_.shaders[t]] += body_.areas[t]);
                    all += body_.areas[t];
                }
            if (byShader.empty() || all > kBiggest || (byShader.size() > 2 && most < 0.8f * all))
                continue;
            for (const auto& shader : byShader) {
                PointTree middles;
                for (u32 t = 0; t < pieceOfTri_.size(); ++t)
                    if (pieceOfTri_[t] == piece && body_.shaders[t] == shader.first)
                        middles.Add(body_.Middle(t), t);
                middles.Build();
                std::array<Near, 1> near;
                for (u32 t = 0; t < pieceOfTri_.size(); ++t)
                    if (!pieceOfTri_[t] && body_.shaders[t] == shader.first && middles.Nearest(body_.Middle(t), near) && near[0].distance < kClose)
                        pieceOfTri_[t] = piece;
            }
        }
    }

    Body body_;
    std::vector<Hold> holds_;
    std::vector<u32> pieceOfPoint_, pieceOfTri_;
    std::vector<Surface> surface_;
    std::vector<PointTree> points_;
};

// Which piece each point of a model goes to, and how sure we are. The cuts go where two pieces cost the same.
class Pieces {
public:
    Pieces(const Body& body, const Stock& stock) : body_(body), stock_(stock), n_(stock.pieces.size())
    {
        MeasureCosts();
        Smooth();
        KeepPartsWhole();
    }

    float Cost(u32 point, size_t piece) const { return cost_[point * n_ + piece]; }
    u32 Of(u32 point) const { return own_[point]; }

    std::vector<float> Areas() const
    {
        std::vector<float> out(n_);
        for (size_t v = 0; v < own_.size(); ++v)
            out[own_[v]] += area_[v];
        return out;
    }

    void Drop(u32 piece)   // gives it back to the car itself
    {
        for (size_t v = 0; v < own_.size(); ++v)
            if (own_[v] == piece) {
                own_[v] = 0;
                At(v, 0) = -1;
            }
    }

    // tiny specks go to whatever is around them
    void Clean()
    {
        constexpr float kSpeck = 0.01f, kBodySpeck = 0.15f, kShare = 0.3f;   // m2, m2, and a share of the part it's on
        for (int round = 0; round < 4; ++round) {
            Groups patches(own_.size());
            for (const auto& e : edges_)
                if (own_[e.first] == own_[e.second])
                    patches.Join(e.first, e.second);
            std::map<u32, float> size;
            for (u32 v = 0; v < own_.size(); ++v)
                size[patches.Of(v)] += area_[v];
            std::map<u32, std::map<u32, u32>> around;   // which pieces a small patch touches, and how often
            for (const auto& e : edges_)
                if (own_[e.first] != own_[e.second])
                    for (const auto& [a, b] : {e, std::make_pair(e.second, e.first)}) {
                        const u32 patch = patches.Of(a);
                        if (size[patch] < (own_[a] ? kSpeck : kBodySpeck) && size[patch] < kShare * partArea_[part_[a]])
                            ++around[patch][own_[b]];
                    }
            if (around.empty())
                return;
            for (u32 v = 0; v < own_.size(); ++v) {
                const auto it = around.find(patches.Of(v));
                if (it == around.end())
                    continue;
                own_[v] = std::max_element(it->second.begin(), it->second.end(), [](auto& a, auto& b) { return a.second < b.second; })->first;
                At(v, own_[v]) = Lowest(v) - 1e-4f;
            }
        }
    }

private:
    float& At(size_t point, size_t piece) { return cost_[point * n_ + piece]; }
    float Lowest(size_t point) const { return *std::min_element(cost_.begin() + point * n_, cost_.begin() + (point + 1) * n_); }

    void MeasureCosts()
    {
        const size_t points = body_.points.size();
        std::vector<Vec> normals(points);
        std::vector<u32> shaders(points);
        area_.resize(points);
        for (size_t t = 0; t < body_.tris.size(); ++t)
            for (int c = 0; c < 3; ++c) {
                const u32 a = body_.tris[t][c], b = body_.tris[t][(c + 1) % 3];
                normals[a] = normals[a] + body_.normals[t] * body_.areas[t];
                shaders[a] = body_.shaders[t];
                area_[a] += body_.areas[t] / 3;
                edges_.push_back({a, b});
            }
        cost_.resize(points * n_);
        Parallel(points, [&](size_t from, size_t to) {
            for (size_t v = from; v < to; ++v)
                for (size_t k = 0; k < n_; ++k)
                    At(v, k) = stock_.Cost(k, body_.points[v], Unit(normals[v]), shaders[v],
                                           k ? *std::min_element(&At(v, 0), &At(v, 0) + k) : 1e9f);
        });
    }

    void Smooth()
    {
        std::vector<float> sum;
        std::vector<u32> count(body_.points.size());
        for (const auto& e : edges_) {
            ++count[e.first];
            ++count[e.second];
        }
        for (int round = 0; round < 6; ++round) {
            sum.assign(cost_.size(), 0);
            for (const auto& e : edges_)
                for (size_t k = 0; k < n_; ++k) {
                    sum[e.first * n_ + k] += At(e.second, k);
                    sum[e.second * n_ + k] += At(e.first, k);
                }
            for (size_t v = 0; v < count.size(); ++v)
                for (size_t k = 0; k < n_ && count[v]; ++k)
                    At(v, k) = (At(v, k) + sum[v * n_ + k] / count[v]) / 2;
        }
    }

    void Choose()
    {
        own_.resize(body_.points.size());
        for (size_t v = 0; v < own_.size(); ++v)
            own_[v] = static_cast<u32>(std::min_element(cost_.begin() + v * n_, cost_.begin() + (v + 1) * n_) - (cost_.begin() + v * n_));
    }

    // If a separate part is mostly one piece, then all of it is that piece. Nothing can swing on the other parts.
    void KeepPartsWhole()
    {
        constexpr float kMost = 0.65f, kTiny = 0.004f;                       // share of the part, m2
        constexpr float kReach = 0.3f, kSwingReach = 0.15f;                  // meters
        constexpr float kOtherToo = 0.4f, kBodyToo = 0.35f, kNever = 9;      // share of the stock car's piece, share of
                                                                             // the part
        Choose();
        Groups parts(own_.size());
        for (const auto& e : edges_)
            parts.Join(e.first, e.second);
        part_.resize(own_.size());
        std::map<u32, std::vector<float>> shares;
        for (u32 v = 0; v < own_.size(); ++v) {
            part_[v] = parts.Of(v);
            partArea_[part_[v]] += area_[v];
            auto& share = shares[part_[v]];
            share.resize(n_);
            share[own_[v]] += area_[v];
        }
        std::map<u32, int> whole;   // which piece a part is, or -1
        for (const auto& [part, share] : shares) {
            const int best = static_cast<int>(std::max_element(share.begin(), share.end()) - share.begin());
            bool others = false;    // a good amount of it is another piece too
            for (int k = 0; k < static_cast<int>(n_); ++k)
                others = others || (k != best && share[k] > 0 && share[k] >= (k ? kOtherToo * stock_.areas[k] : kBodyToo * partArea_[part]));
            whole[part] = partArea_[part] < kTiny || (!others && share[best] >= kMost * partArea_[part]) ? best : -1;
        }
        for (size_t v = 0; v < own_.size(); ++v) {   // unless it's too far away for that piece
            int& piece = whole[part_[v]];
            if (piece >= 0 && At(v, piece) - Lowest(v) >= (stock_.hinged[piece] ? kSwingReach : kReach))
                piece = -1;
        }
        for (size_t v = 0; v < own_.size(); ++v) {
            const int piece = whole[part_[v]];
            for (size_t k = 1; k < n_ && piece < 0; ++k)
                if (stock_.hinged[k]) {
                    At(v, 0) = std::min(At(v, 0), At(v, k));
                    At(v, k) = kNever;
                }
            for (size_t k = 0; k < n_ && piece >= 0; ++k)
                At(v, k) = static_cast<int>(k) == piece ? 0.f : 1.f;
        }
        Choose();
    }

    const Body& body_;
    const Stock& stock_;
    const size_t n_;
    std::vector<float> cost_, area_;   // by point and piece; by point
    std::vector<std::pair<u32, u32>> edges_;
    std::vector<u32> own_, part_;      // of the points
    std::map<u32, float> partArea_;
};

float HalfToFloat(u16 h)
{
    const int e = h >> 10 & 31, m = h & 1023;
    const float v = e ? std::ldexp(static_cast<float>(m + 1024), e - 25) : std::ldexp(static_cast<float>(m), -24);
    return h & 0x8000 ? -v : v;
}

u16 FloatToHalf(float f)
{
    const u16 sign = std::signbit(f) ? 0x8000 : 0;
    f = std::min(std::fabs(f), 65504.f);
    if (f < std::ldexp(1.f, -14))
        return static_cast<u16>(sign | std::lround(std::ldexp(f, 24)));
    int e;
    const long m = std::lround(std::ldexp(std::frexp(f, &e), 11));   // 1024..2048
    return static_cast<u16>(sign | ((e + 14) << 10) + (m - 1024));
}

// A mesh's vertices, in a form we can blend. All of the game's layouts with bones are about the same: the position (4
// x i16), sometimes normal and tangent (3 floats each), the bones and weights, a color, UVs (2 half floats each), and
// if there weren't any normals, the tangent frame at the end (a quaternion in 4 x i16).
class Vertices {
public:
    Vertices(const Bytes& data, const Body::Part& part)
        : bytes(data.begin() + part.mesh.vertices, data.begin() + part.mesh.vertices + static_cast<size_t>(part.mesh.stride) * part.mesh.count),
          stride_(part.mesh.stride), bones_(part.bones), frame_(part.bones == 8 && Framed() ? stride_ - 8 : stride_)
    {
    }

    u8* Bones(u32 vertex) { return bytes.data() + static_cast<size_t>(stride_) * vertex + bones_; }

    void Add(AddedPoint& p)
    {
        const size_t to = bytes.size();
        const AddedPoint::Source& most = *std::max_element(p.from.begin(), p.from.end(), [](auto& a, auto& b) { return a.share < b.share; });
        bytes.resize(to + stride_);
        std::memcpy(bytes.data() + to, bytes.data() + static_cast<size_t>(stride_) * most.vertex, stride_);
        if (p.from.size() == 1)
            return;
        for (size_t at = 0; at < 8; at += 2)
            WrU16(bytes, to + at, Round(Mix(p, at, &Vertices::I16)));
        if ((bones_ - 8) % 12 == 0)
            for (size_t at = 8; at < bones_; at += 12)
                MixUnit<3>(p, to, at, &Vertices::F32, [&](size_t o, float v) { WrF32(bytes, o, v); }, 1);
        for (size_t at = bones_ + 8; at < std::min<size_t>(bones_ + 12, frame_); ++at)
            bytes[to + at] = static_cast<u8>(std::clamp(std::lround(Mix(p, at, &Vertices::Byte)), 0L, 255L));
        for (size_t at = bones_ + 12; at < frame_; at += 2)
            WrU16(bytes, to + at, FloatToHalf(Mix(p, at, &Vertices::Half)));
        if (frame_ < stride_) {
            const size_t first = static_cast<size_t>(stride_) * p.from[0].vertex + frame_;
            for (AddedPoint::Source& s : p.from) {   // a frame and its negative are the same rotation
                float dot = 0;
                for (size_t c = 0; c < 4; ++c)
                    dot += I16(first + 2 * c) * I16(static_cast<size_t>(stride_) * s.vertex + frame_ + 2 * c);
                s.flipped = dot < 0;
            }
            MixUnit<4>(p, to, frame_, &Vertices::I16, [&](size_t o, float v) { WrU16(bytes, o, Round(v)); }, 32767);
        }
    }

    Bytes bytes;

private:
    using Get = float (Vertices::*)(size_t) const;
    float I16(size_t at) const { return static_cast<i16>(RdU16(bytes, at)); }
    float F32(size_t at) const { return RdF32(bytes, at); }
    float Half(size_t at) const { return HalfToFloat(RdU16(bytes, at)); }
    float Byte(size_t at) const { return bytes[at]; }
    static u16 Round(float v) { return static_cast<u16>(static_cast<i16>(std::clamp(std::lround(v), -32767L, 32767L))); }

    bool Framed() const
    {
        for (size_t at = stride_ - 8; at < bytes.size(); at += stride_) {
            float sum = 0;
            for (size_t c = 0; c < 4; ++c)
                sum += I16(at + 2 * c) * I16(at + 2 * c);
            if (std::fabs(std::sqrt(sum) / 32767 - 1) > 0.01f)
                return false;
        }
        return true;
    }

    float Mix(const AddedPoint& p, size_t at, Get get) const
    {
        float sum = 0;
        for (const AddedPoint::Source& s : p.from)
            sum += (s.flipped ? -s.share : s.share) * (this->*get)(static_cast<size_t>(stride_) * s.vertex + at);
        return sum;
    }

    template <size_t N, class Put>
    void MixUnit(const AddedPoint& p, size_t to, size_t at, Get get, Put put, float length)
    {
        const size_t size = 32767 == length ? 2 : 4;
        std::array<float, N> v;
        float sum = 0;
        for (size_t c = 0; c < N; ++c) {
            v[c] = Mix(p, at + size * c, get);
            sum += v[c] * v[c];
        }
        if (sum > 0)   // otherwise use what the closest one has
            for (size_t c = 0; c < N; ++c)
                put(to + at + size * c, v[c] * length / std::sqrt(sum));
    }

    const u32 stride_, bones_;
    size_t frame_;   // where the tangent frame is, or the stride if there isn't one
};

struct CutMesh {
    std::vector<std::array<u32, 3>> tris;
    std::vector<u32> own;   // the piece each point is on
    std::vector<AddedPoint> added;
};

// splits triangles that are on two pieces where both cost the same, and gives each side separate points
CutMesh Cut(const Body& body, const Body::Part& part, const Pieces& pieces)
{
    using Corner = std::array<float, 3>;   // a spot on the triangle, as how much of each corner
    CutMesh out;
    for (u32 v = 0; v < part.mesh.count; ++v)
        out.own.push_back(pieces.Of(part.first + v));
    std::map<std::pair<u32, std::vector<std::pair<u32, int>>>, u32> made;
    for (u32 t = part.firstTri; t < part.firstTri + part.tris; ++t) {
        const std::array<u32, 3> tri = {body.tris[t][0] - part.first, body.tris[t][1] - part.first, body.tris[t][2] - part.first};
        const std::set<u32> here = {out.own[tri[0]], out.own[tri[1]], out.own[tri[2]]};
        if (here.size() == 1) {
            out.tris.push_back(tri);
            continue;
        }
        const auto ahead = [&](u32 piece, u32 other, const Corner& at) {   // below 0 means the other one wins
            float sum = 0;
            for (int c = 0; c < 3; ++c) {
                const u32 v = part.first + tri[c];
                const auto cost = [&](u32 k) { return pieces.Cost(v, k) - (pieces.Of(v) == k ? 1e-5f : 0); };
                sum += at[c] * (cost(piece) - cost(other));
            }
            return sum;
        };
        for (const u32 piece : here) {
            std::vector<Corner> shape = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
            for (const u32 other : here) {
                if (other == piece)
                    continue;
                std::vector<Corner> rest;
                for (size_t k = 0; k < shape.size(); ++k) {
                    const Corner &a = shape[k], &b = shape[(k + 1) % shape.size()];
                    const float x = ahead(piece, other, a), y = ahead(piece, other, b);
                    if (x <= 0)
                        rest.push_back(a);
                    if ((x < 0 && y > 0) || (x > 0 && y < 0))
                        rest.push_back(a + (b - a) * (x / (x - y)));
                }
                shape = std::move(rest);
            }
            std::vector<u32> corners;
            for (const Corner& at : shape) {
                std::vector<std::pair<u32, int>> key;
                AddedPoint p;
                for (int c = 0; c < 3; ++c)
                    if (at[c] > 1e-4f) {
                        key.push_back({tri[c], static_cast<int>(std::lround(at[c] * 4096))});
                        p.from.push_back({tri[c], at[c], false});
                    }
                if (key.size() == 1 && out.own[key[0].first] == piece) {
                    corners.push_back(key[0].first);
                    continue;
                }
                if (key.size() == 1)
                    key[0].second = 4096;
                std::sort(key.begin(), key.end());
                const auto [it, isNew] = made.insert({{piece, key}, static_cast<u32>(out.own.size())});
                if (isNew) {
                    out.own.push_back(piece);
                    out.added.push_back(std::move(p));
                }
                corners.push_back(it->second);
            }
            for (size_t k = 1; k + 1 < corners.size(); ++k)
                if (corners[0] != corners[k] && corners[k] != corners[k + 1] && corners[0] != corners[k + 1])
                    out.tris.push_back({corners[0], corners[k], corners[k + 1]});
        }
    }
    return out;
}

// turns triangles into strips with a restart mark in between, which is how the game draws them
std::vector<u16> Strips(const std::vector<std::array<u32, 3>>& tris)
{
    std::map<std::pair<u32, u32>, std::vector<u32>> byEdge;
    for (u32 t = 0; t < tris.size(); ++t)
        for (int c = 0; c < 3; ++c)
            byEdge[{tris[t][c], tris[t][(c + 1) % 3]}].push_back(t);
    std::vector<bool> used(tris.size());
    std::vector<u16> out;
    for (u32 t = 0; t < tris.size(); ++t) {
        if (used[t])
            continue;
        std::vector<u32> best, taken;
        for (int turn = 0; turn < 3; ++turn) {
            std::vector<u32> strip = {tris[t][turn], tris[t][(turn + 1) % 3], tris[t][(turn + 2) % 3]}, in = {t};
            for (bool more = true; more;) {
                more = false;
                const u32 a = strip[strip.size() - 2], b = strip.back();
                const auto it = byEdge.find(strip.size() % 2 ? std::make_pair(b, a) : std::make_pair(a, b));
                for (size_t k = 0; it != byEdge.end() && k < it->second.size() && !more; ++k) {
                    const u32 next = it->second[k];
                    if (used[next] || std::find(in.begin(), in.end(), next) != in.end())
                        continue;
                    for (int c = 0; c < 3; ++c)
                        if (tris[next][c] != a && tris[next][c] != b)
                            strip.push_back(tris[next][c]);
                    in.push_back(next);
                    more = true;
                }
            }
            if (in.size() > taken.size()) {
                best = std::move(strip);
                taken = std::move(in);
            }
        }
        for (const u32 k : taken)
            used[k] = true;
        if (!out.empty())
            out.push_back(0xFFFF);
        for (const u32 v : best)
            out.push_back(static_cast<u16>(v));
    }
    return out;
}

// puts the new points, triangles and bones into a model's meshes
bool Rebuild(Resource& r, const Body& body, const Pieces& pieces, const Stock& stock, WireReport& report, std::string* why)
{
    constexpr size_t kBufferAlign = 0x10, kEndAlign = 0x80, kMostPoints = 0xFFFF;
    std::vector<Mesh> meshes;
    ReadMeshes(r, meshes);
    const Bytes& data = r.Block(1);
    Bytes head = r.Block(0), out;
    std::map<u32, std::pair<Bytes, u32>> buffers;   // by where they used to be: the bytes, and the word in the header
                                                    // that says where they are
    std::vector<Bytes> indices, vertices;
    for (const Mesh& m : meshes) {
        indices.emplace_back(data.begin() + m.indices, data.begin() + m.indices + m.indexBytes);
        vertices.emplace_back(data.begin() + m.vertices, data.begin() + m.vertices + m.vertexBytes);
    }
    for (const Body::Part& part : body.parts) {
        const Mesh& m = part.mesh;
        CutMesh cut = Cut(body, part, pieces);
        if (cut.own.size() > kMostPoints) {
            *why = Fmt("a mesh of model %08X would get more than %u points: split it", static_cast<u32>(r.id), static_cast<u32>(kMostPoints));
            return false;
        }
        Vertices points(data, part);
        for (AddedPoint& p : cut.added)
            points.Add(p);
        Parallel(cut.own.size(), [&](size_t from, size_t to) {
            for (size_t v = from; v < to; ++v) {
                Vec at;
                for (size_t c = 0; c < 3; ++c)
                    at[c] = static_cast<i16>(RdU16(points.bytes, m.stride * v + 2 * c)) * kMeshUnit;
                stock.Weigh(cut.own[v], at, points.Bones(static_cast<u32>(v)));
            }
        });
        if (cut.added.empty()) {
            std::copy(points.bytes.begin(), points.bytes.end(), vertices[part.number].begin());
            continue;
        }
        points.bytes.resize((points.bytes.size() + kBufferAlign - 1) / kBufferAlign * kBufferAlign);
        vertices[part.number] = std::move(points.bytes);
        const std::vector<u16> strips = Strips(cut.tris);
        Bytes& to = indices[part.number];
        to.assign((strips.size() * 2 + kBufferAlign - 1) / kBufferAlign * kBufferAlign, 0);
        std::memcpy(to.data(), strips.data(), strips.size() * 2);
        WrU32(head, m.header + 0x1C, static_cast<u32>(strips.size()));
        WrU32(head, m.header + 0x44, 2);
        report.points += static_cast<u32>(cut.added.size());
        report.added[{r.id, part.number}] = std::move(cut.added);
    }
    for (size_t k = 0; k < meshes.size(); ++k) {
        WrU32(head, meshes[k].header + 0x40, static_cast<u32>(indices[k].size()));
        WrU32(head, meshes[k].header + 0x58, static_cast<u32>(vertices[k].size()));
        buffers[meshes[k].indices] = {std::move(indices[k]), meshes[k].header + 0x3C};
        buffers[meshes[k].vertices] = {std::move(vertices[k]), meshes[k].header + 0x54};
    }
    if (buffers.size() != 2 * meshes.size()) {
        *why = Fmt("two meshes of model %08X share their points", static_cast<u32>(r.id));
        return false;
    }
    for (const auto& buffer : buffers) {
        out.resize((out.size() + kBufferAlign - 1) / kBufferAlign * kBufferAlign);
        WrU32(head, buffer.second.second, static_cast<u32>(out.size()));
        out.insert(out.end(), buffer.second.first.begin(), buffer.second.first.end());
    }
    out.resize((out.size() + kEndAlign - 1) / kEndAlign * kEndAlign);
    r.SetBlock(0, std::move(head));
    r.SetBlock(1, std::move(out));
    return true;
}

}  // namespace

bool WireDamage(Bundle& car, const Bundle& stockCar, WireReport& out, std::string* why)
{
    out = {};
    DamageRig rig, own;
    if (!ReadDamageRig(stockCar, rig, why)) {
        *why = "the vanilla car: " + *why;
        return false;
    }
    if (!ReadDamageRig(car, own, why))
        return false;
    if (own.parents != rig.parents) {
        *why = "it doesn't have the vanilla car's skeleton";
        return false;
    }
    Stock stock;
    if (!stock.Load(stockCar, rig)) {
        *why = "the vanilla car doesn't have a body to copy the damage from";
        return false;
    }
    Body whole;
    if (!Biggest(car, rig.parents.size(), whole)) {
        *why = "none of its meshes have bones and weights, so export it with the vanilla car's vertex layout";
        return false;
    }
    stock.FitTo(whole);

    std::vector<std::pair<Resource*, std::unique_ptr<Body>>> models;
    std::vector<std::unique_ptr<Pieces>> pieces;
    size_t main = 0;   // the most detailed body
    for (Resource& r : car.res) {
        auto body = std::make_unique<Body>();
        if (r.type != kRenderableType)
            continue;
        if (!ReadBody(car, r, rig.parents.size(), *body)) {
            ++out.boneless;
            continue;
        }
        pieces.push_back(std::make_unique<Pieces>(*body, stock));
        models.push_back({&r, std::move(body)});
        if (models.back().second->points.size() > models[main].second->points.size())
            main = models.size() - 1;
    }
    for (size_t k = 0; k < stock.pieces.size(); ++k)
        out.pieces.push_back({stock.pieces[k], stock.areas[k], 0});
    // A door or the hood swings if a model has enough of it (it can be a separate model), or if the body it goes with
    // does.
    constexpr float kEnough = 0.4f;
    const std::vector<float> mainAreas = pieces[main]->Areas();
    for (size_t m = 0; m < models.size(); ++m) {
        const std::vector<float> found = pieces[m]->Areas();
        for (size_t k = 1; k < found.size(); ++k)
            if (stock.hinged[k] && std::max(found[k], mainAreas[k]) < kEnough * stock.areas[k])
                pieces[m]->Drop(static_cast<u32>(k));
        pieces[m]->Clean();
        const std::vector<float> areas = pieces[m]->Areas();
        for (size_t k = 0; k < areas.size(); ++k)
            out.pieces[k].area = std::max(out.pieces[k].area, areas[k]);
        if (!Rebuild(*models[m].first, *models[m].second, *pieces[m], stock, out, why))
            return false;
        ++out.models;
    }
    return true;
}
