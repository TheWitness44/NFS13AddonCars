// Stance: camber, track width, wheel size and ride height. It's only visual, so the car drives the same. We just move
// the wheels and the body at the point where the game passes them to its drawing code.
#pragma once

#include "tuning.hpp"

struct Tyre {
    float radius = 0, edge = 0;   // edge: how far the tread goes in from the middle of the wheel
};
constexpr float kTyreUnit = 0.0025f;   // the unit of the bytes at kSpecTyres: radius and edge, front and rear

struct Stance {
    float lift = 0;                      // meters, and so is track
    std::array<float, 2> camber = {};    // radians, positive leans the top in. Front and rear
    std::array<float, 2> track = {};     // outwards, for each wheel
    std::array<float, 2> size = {1, 1};
};
Stance StanceOf(const std::array<u32, kStanceCount>& percent);

// Changes where a wheel is on the car (4 rows: axle, two across it, position) for the stance. It always stays on the
// ground.
void PlaceWheel(const Stance& s, const std::array<Tyre, 2>& tyres, float* wheel);

// for the running game. You can call it any time and it shows on the next frame. key: KeyOf
void SetStance(u32 key, const Stance& s);
using WheelFn = void(__fastcall*)(u8* draw, void*, u32 wheel, float spin, const float* place);   // 0x8E14C0
extern WheelFn g_wheel;
void __fastcall WheelHook(u8* draw, void*, u32 wheel, float spin, const float* place);
