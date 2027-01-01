// Finds the vertices and indices of a car's meshes.
#pragma once

#include "bundle.hpp"

// A renderable (type 5): +0x12 u16 mesh count, +0x14 pointer to the mesh pointers.
// A mesh: +0x1C index count, +0x3C index data, +0x40 its size, +0x44 bytes per index, +0x54 vertex data, +0x58 its
// size. Both are in block 1 and zero padded to 16 bytes. The import at +0x20 is its material.
struct Mesh {
    u32 indices, indexBytes, indexSize, vertices, vertexBytes, count, stride;
    u32 indexCount;
    u32 header;   // where it is in block 0
};

constexpr u32 kRenderableType = 5;

bool ReadMeshes(const Resource& r, std::vector<Mesh>& out);

// turns the mesh's strips into triangles that all face the same way
std::vector<std::array<u32, 3>> ReadTriangles(const Bytes& data, const Mesh& m);

// where a vertex has its bones (4 bytes, then 4 bytes of weights), or 0 if it doesn't have any
u32 BonesOffset(const Bytes& data, const Mesh& m, size_t bones);

constexpr float kMeshUnit = 10 / 32767.f;   // in meters. A vertex starts with its position as three i16

inline std::array<float, 3> ReadPoint(const Bytes& data, const Mesh& m, u32 vertex)
{
    std::array<float, 3> p;
    for (size_t c = 0; c < 3; ++c)
        p[c] = static_cast<i16>(RdU16(data, m.vertices + static_cast<size_t>(m.stride) * vertex + 2 * c)) * kMeshUnit;
    return p;
}
