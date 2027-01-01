#include "sculptlive.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>

MeshFn g_loadMesh, g_freeMesh;
DrawFrameFn g_drawFrame;

namespace {

template <class T> T& Field(void* base, u32 off) { return *reinterpret_cast<T*>(static_cast<u8*>(base) + off); }

// A renderable in memory: +0x12 u16 mesh count, +0x14 their pointers. A mesh: +0x2C its vertex buffer, which has the
// buffer, +0x0C the points in memory and +0x10 their size.
struct VertexBuffer {
    ID3D11Buffer* buffer;
    u32 unknown[2];
    u8* points;
    u32 size;
};

VertexBuffer* BufferOf(u8* renderable, u32 mesh)
{
    return Field<VertexBuffer*>(Field<u8**>(renderable, 0x14)[mesh], 0x2C);
}

struct LiveMesh {   // a mesh that some zone pulls
    u32 mesh = 0, first = 0, end = 0;   // the points that zones move are somewhere in here
    Bytes own;                          // what those points are in the file
};

struct Live {   // a renderable the game has loaded
    u32 part = 0;
    u32 shape = 0;        // what g_shape was when it got its shape
    bool ready = false;   // it has its buffers
    std::vector<LiveMesh> meshes;
};

std::mutex g_lock;   // covers all of these, since the game can load on a different thread than it draws on
std::vector<SculptPart> g_parts;
std::vector<float> g_shares;   // by zone
std::map<u8*, Live> g_live;
ID3D11DeviceContext** g_context;
std::atomic<u32> g_shape{0};   // goes up with every change
u32 g_drawn = 0;               // what it was on the last frame

// a mesh's points with every zone pulled as far as it is right now
void Shape(const SculptPart& part, const LiveMesh& m, Bytes& out)
{
    const SculptMeshInfo& info = part.meshes[m.mesh];
    out = m.own;
    struct Sum {
        float move[3], turn[4];
        bool any;
    };
    std::vector<Sum> sums(m.end - m.first);
    for (const SculptPull& pull : part.pulls) {
        const float share = pull.mesh == m.mesh ? g_shares[pull.zone] : 0;
        if (share <= 0)
            continue;
        for (const SculptPoint& p : pull.points) {
            Sum& s = sums[p.vertex - m.first];
            for (int c = 0; c < 3; ++c)
                s.move[c] += share * p.move[c];
            for (int c = 0; c < 4; ++c)
                s.turn[c] += share * 2 * p.turn[c];
            s.any = true;
        }
    }
    const auto word = [](float v) { return static_cast<i16>(std::lround(std::clamp(v, -32767.0f, 32767.0f))); };
    for (size_t v = 0; v < sums.size(); ++v) {
        if (!sums[v].any)
            continue;
        i16* at = reinterpret_cast<i16*>(out.data() + v * info.stride);
        for (int c = 0; c < 3; ++c)
            at[c] = word(at[c] + sums[v].move[c]);
        if (!info.turn)
            continue;
        i16* turn = at + info.turn / 2;
        float q[4], length = 0;
        for (int c = 0; c < 4; ++c) {
            q[c] = turn[c] + sums[v].turn[c];
            length += q[c] * q[c];
        }
        length = std::sqrt(length);
        for (int c = 0; c < 4 && length > 1; ++c)
            turn[c] = word(q[c] * 32767 / length);
    }
}

// records what the game loaded, if it's the renderable this part was made from
bool Take(u8* renderable, u32 number, Live& live)
{
    const SculptPart& part = g_parts[number];
    if (Field<u16>(renderable, 0x12) != part.meshes.size())
        return false;
    live.part = number;
    for (u32 k = 0; k < part.meshes.size(); ++k) {
        LiveMesh m;
        m.mesh = k;
        m.first = part.meshes[k].vertices;
        for (const SculptPull& pull : part.pulls)
            if (pull.mesh == k)
                for (const SculptPoint& p : pull.points) {
                    m.first = std::min<u32>(m.first, p.vertex);
                    m.end = std::max<u32>(m.end, p.vertex + 1u);
                }
        if (m.first >= m.end)
            continue;
        const VertexBuffer* b = BufferOf(renderable, k);
        const u32 stride = part.meshes[k].stride;
        if (!b || !b->points || b->size != part.meshes[k].vertices * stride)
            return false;
        m.own.assign(b->points + m.first * stride, b->points + m.end * stride);
        live.meshes.push_back(std::move(m));
    }
    return true;
}

}  // namespace

// The game copies the points into the buffers in here. They only have the new shape while that happens, so anything
// else the game does with them (like loading again from the same memory) starts from the original shape.
int __stdcall LoadMeshHook(u8* renderable)
{
    const u32 mark = Field<u16>(renderable, kSculptMark);
    if (!mark || mark > g_parts.size())
        return g_loadMesh(renderable);
    {
        std::lock_guard<std::mutex> hold(g_lock);
        Live live;
        g_live.erase(renderable);
        if (!Take(renderable, mark - 1, live))
            return g_loadMesh(renderable);
        live.shape = g_shape;
        const SculptPart& part = g_parts[live.part];
        Bytes shaped;
        for (const LiveMesh& m : live.meshes) {
            Shape(part, m, shaped);
            std::memcpy(BufferOf(renderable, m.mesh)->points + m.first * part.meshes[m.mesh].stride, shaped.data(), shaped.size());
        }
        g_live.emplace(renderable, std::move(live));
    }
    const int r = g_loadMesh(renderable);
    std::lock_guard<std::mutex> hold(g_lock);
    Live& live = g_live[renderable];
    for (const LiveMesh& m : live.meshes)
        std::memcpy(BufferOf(renderable, m.mesh)->points + m.first * g_parts[live.part].meshes[m.mesh].stride, m.own.data(), m.own.size());
    live.ready = true;
    if (live.shape != g_shape)
        ++g_shape;   // a zone moved in the meantime, so the next frame fixes it
    return r;
}

int __stdcall FreeMeshHook(u8* renderable)
{
    if (Field<u16>(renderable, kSculptMark)) {
        std::lock_guard<std::mutex> hold(g_lock);
        g_live.erase(renderable);
    }
    return g_freeMesh(renderable);
}

// The game draws on a separate thread, which uses the graphics device from inside 0x476F20 until the frame is done.
// It's still waiting here, so we can use the device.
int __fastcall DrawFrameHook(void* self, void*)
{
    if (g_drawn != g_shape) {
        std::lock_guard<std::mutex> hold(g_lock);
        g_drawn = g_shape;
        Bytes shaped;
        for (auto& [renderable, live] : g_live) {
            if (!live.ready || live.shape == g_drawn)
                continue;
            live.shape = g_drawn;
            const SculptPart& part = g_parts[live.part];
            for (const LiveMesh& m : live.meshes) {
                ID3D11Buffer* buffer = BufferOf(renderable, m.mesh)->buffer;
                if (!buffer || !*g_context)
                    continue;
                Shape(part, m, shaped);
                const u32 stride = part.meshes[m.mesh].stride;
                const D3D11_BOX box = {m.first * stride, 0, 0, m.end * stride, 1, 1};
                (*g_context)->UpdateSubresource(buffer, 0, &box, shaped.data(), 0, 0);
            }
        }
    }
    return g_drawFrame(self, nullptr);
}

void StartSculpt(std::vector<SculptPart> parts, size_t zones, void* deviceContext)
{
    g_parts = std::move(parts);
    g_shares.assign(zones, 0.0f);
    g_context = static_cast<ID3D11DeviceContext**>(deviceContext);
}

void PullZone(size_t zone, float share)
{
    std::lock_guard<std::mutex> hold(g_lock);
    if (zone < g_shares.size() && g_shares[zone] != share) {
        g_shares[zone] = share;
        ++g_shape;
    }
}
