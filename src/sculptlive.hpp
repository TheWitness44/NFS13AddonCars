// The part of Autosculpt that runs in the game. It gives the marked meshes (sculpt.hpp) the shape their zones say,
// when the game loads them and whenever you move a slider. The addresses it hooks are in customize.cpp with all the
// other patches.
#pragma once

#include "sculpt.hpp"

// the game's functions for a renderable. The first one makes its buffers from the points in memory, the second one
// gives them back
using MeshFn = int(__stdcall*)(u8* renderable);        // 0x9E3CD0, 0x9E3DB0
using DrawFrameFn = int(__fastcall*)(void* self, void*);   // 0x476F20, the last place before the drawing thread starts a
                                                           // frame
constexpr u32 kDeviceContext = 0x11ACD7C;

extern MeshFn g_loadMesh, g_freeMesh;
extern DrawFrameFn g_drawFrame;
int __stdcall LoadMeshHook(u8* renderable);
int __stdcall FreeMeshHook(u8* renderable);
int __fastcall DrawFrameHook(void* self, void*);

// Call this before the hooks are in. deviceContext is where the game keeps its ID3D11DeviceContext pointer. All zones
// start at 0.
void StartSculpt(std::vector<SculptPart> parts, size_t zones, void* deviceContext);
// sets how far a zone is pulled, 0 to 1. Cars on screen change on the next frame
void PullZone(size_t zone, float share);
