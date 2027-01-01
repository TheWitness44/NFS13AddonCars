#include "stance.hpp"

#include <cmath>

// What the game draws a car from (addresses for NFS13.exe 1.5): +0x00 where the body is in the world (4 rows), +0x260
// its graphics spec {resource, offset}, +0x280 where the wheels are on the car. 0x8E14C0 fills in the wheels one at a
// time, and by then the first two are already there. It's the same for racers, parked cars and traffic.
constexpr u32 kDrawSpec = 0x260, kDrawVehicle = 0x29C, kWheelCount = 0x13;

namespace {

float Dot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

ByCar<Stance> g_stances;

}  // namespace

WheelFn g_wheel;

Stance StanceOf(const std::array<u32, kStanceCount>& percent)
{
    const auto both = [&](size_t k) { return (static_cast<int>(percent[k]) - 50) / 50.0f; };   // -1 to 1
    Stance s;
    s.lift = both(0) * 0.10f;
    for (size_t axle = 0; axle < 2; ++axle) {
        s.camber[axle] = percent[1 + axle] / 100.0f * 12 * 3.14159265f / 180;
        s.track[axle] = both(3 + axle) * 0.08f;
        s.size[axle] = 1 + both(5 + axle) * 0.10f;
    }
    return s;
}

void PlaceWheel(const Stance& s, const std::array<Tyre, 2>& tyres, float* wheel)
{
    float* at = wheel + 12;
    const size_t axle = at[2] > 0 ? 0 : 1;
    const float side = at[0] < 0 ? -1.0f : 1.0f, c = std::cos(s.camber[axle]), n = std::sin(s.camber[axle]);
    // out is along the axle, up is across it
    float out[3], up[3];
    const float length = std::sqrt(Dot(wheel, wheel)) * (wheel[0] * side < 0 ? -1.0f : 1.0f);
    if (!length)
        return;
    for (int k = 0; k < 3; ++k)
        out[k] = wheel[k] / length;
    for (int k = 0; k < 3; ++k)
        up[k] = (k == 1) - out[k] * out[1];
    const float upright = std::sqrt(Dot(up, up));
    if (upright < 0.1f)   // a wheel lying on its side doesn't have any camber
        return;
    for (float& v : up)
        v /= upright;
    for (int row = 0; row < 3; ++row) {
        float* v = wheel + 4 * row;
        const float a = Dot(v, out), b = Dot(v, up), scale = row ? s.size[axle] : 1;
        for (int k = 0; k < 3; ++k)
            v[k] = (v[k] + out[k] * (a * (c - 1) - b * n) + up[k] * (a * n + b * (c - 1))) * scale;
    }
    const Tyre& t = tyres[axle];
    at[0] += side * s.track[axle];
    at[1] += t.radius * (s.size[axle] * c - 1) + t.edge * n - s.lift;
}

void SetStance(u32 key, const Stance& s) { g_stances.Set(key, s); }

void __fastcall WheelHook(u8* draw, void*, u32 wheel, float spin, const float* place)
{
    const u8* spec = SpecAt(draw + kDrawSpec);
    const Stance* s = spec ? g_stances.Find(KeyOf(*reinterpret_cast<const u32*>(spec + kSpecCar), *reinterpret_cast<const u32*>(draw + kDrawVehicle))) : nullptr;
    if (!s || !spec[kWheelCount])
        return g_wheel(draw, nullptr, wheel, spin, place);
    const u8* t = spec + kSpecTyres;
    const std::array<Tyre, 2> tyres = {Tyre{t[0] * kTyreUnit, t[1] * kTyreUnit}, Tyre{t[2] * kTyreUnit, t[3] * kTyreUnit}};
    alignas(16) float m[16];
    std::memcpy(m, place, sizeof(m));
    PlaceWheel(*s, tyres, m);
    // The body goes up a bit with each wheel, because we can't tell which call is the first one for a car.
    float* body = reinterpret_cast<float*>(draw);
    for (int k = 0; k < 3; ++k)
        body[12 + k] += body[4 + k] * s->lift / spec[kWheelCount];
    g_wheel(draw, nullptr, wheel, spin, m);
}
