// Tests what the TUNING pages do, without the game: where the wheels go, the tone of an engine, and swapping engine
// sounds with a small stand-in for the game's sounds and bundle loader. If you pass it a memory image of NFS13.exe
// 1.5 (with its sections where they are in memory), the swap also runs with the game's sound functions.
//
// In an x86 tools prompt in this folder:
//   cl /nologo /std:c++17 /EHsc /MT /utf-8 /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I..\..\src tuning_test.cpp ..\..\src\stance.cpp
//      ..\..\src\exhaustnote.cpp ..\..\src\soundswap.cpp ..\..\src\common.cpp ..\..\src\third_party\miniz\miniz.c
//      /link /BASE:0x20000000 /DYNAMICBASE:NO
#include <windows.h>

#include <cmath>
#include <cstdio>

#include "exhaustnote.hpp"
#include "soundswap.hpp"
#include "stance.hpp"

namespace {

int g_failed = 0;

void Check(bool cond, const char* what)
{
    if (!cond) {
        std::printf("FAIL: %s\n", what);
        ++g_failed;
    }
}

bool Near(float a, float b, float by = 1e-4f) { return std::abs(a - b) < by; }

// the lowest point of the tread on the car, and how much further in the top of the tire is than the bottom
struct Standing {
    float low = 1e9f, topIn = 0;
};
Standing Stand(const float* wheel, const Tyre& t)
{
    Standing s;
    const float side = wheel[12] < 0 ? -1.0f : 1.0f, axis = wheel[0] * side < 0 ? -1.0f : 1.0f;
    float x[2] = {}, high = -1e9f;
    for (int k = 0; k < 3600; ++k)
        for (const float in : {0.0f, -t.edge * axis}) {
            const float a = k * 3.14159265f / 1800;
            float p[3];
            for (int c = 0; c < 3; ++c)
                p[c] = wheel[12 + c] + wheel[c] * in + (wheel[4 + c] * std::cos(a) + wheel[8 + c] * std::sin(a)) * t.radius;
            if (p[1] < s.low)
                s.low = p[1];
            if (!in && p[1] > high)
                high = p[1], x[0] = p[0];
        }
    float low = 1e9f;
    for (int k = 0; k < 3600; ++k) {
        const float a = k * 3.14159265f / 1800;
        const float y = wheel[13] + (wheel[5] * std::cos(a) + wheel[9] * std::sin(a)) * t.radius;
        if (y < low)
            low = y, x[1] = wheel[12] + (wheel[4] * std::cos(a) + wheel[8] * std::sin(a)) * t.radius;
    }
    s.topIn = (x[1] - x[0]) * side;
    return s;
}

void Wheels()
{
    const std::array<Tyre, 2> tyres = {Tyre{0.33f, 0.11f}, Tyre{0.35f, 0.14f}};
    std::array<u32, kStanceCount> stock;
    for (size_t k = 0; k < kStanceCount; ++k)
        stock[k] = kStanceSet[k].stock;
    // all four wheels, with the axle pointing in or out, steered and turned by some angle
    for (const float x : {-0.8f, 0.8f})
        for (const float z : {-1.3f, 1.3f})
            for (const float flip : {-1.0f, 1.0f})
                for (const float steer : {0.0f, 0.4f, -0.5f})
                    for (const float spin : {0.0f, 1.0f, 2.5f}) {
                        const size_t axle = z > 0 ? 0 : 1;
                        const float c = std::cos(steer), s = std::sin(steer), cr = std::cos(spin), sr = std::sin(spin);
                        const float ax[3] = {c * flip, 0, s * flip}, up[3] = {0, 1, 0}, fwd[3] = {-s, 0, c};
                        float m[16] = {};
                        for (int k = 0; k < 3; ++k) {
                            m[k] = ax[k];
                            m[4 + k] = up[k] * cr + fwd[k] * sr;
                            m[8 + k] = fwd[k] * cr - up[k] * sr;
                        }
                        m[12] = x, m[13] = 0.1f, m[14] = z, m[15] = 1;
                        const float ground = 0.1f - tyres[axle].radius;
                        const auto placed = [&](size_t slider, u32 percent, float* out) {
                            auto set = stock;
                            if (slider < kStanceCount)
                                set[slider] = percent;
                            std::memcpy(out, m, sizeof(m));
                            const Stance stance = StanceOf(set);
                            PlaceWheel(stance, tyres, out);
                            Tyre t = tyres[axle];
                            return Stand(out, t);
                        };
                        float w[16];
                        placed(kStanceCount, 0, w);
                        bool same = true;
                        for (int k = 0; k < 16; ++k)
                            same = same && Near(w[k], m[k], 1e-5f);
                        Check(same, "stock sliders leave a wheel where it is");
                        const Standing cambered = placed(1 + axle, 100, w);
                        Check(Near(cambered.low, ground, 0.002f), "a cambered wheel stands on the ground");
                        Check(cambered.topIn > 0.05f, "a cambered wheel's top is towards the car");
                        Check(Near(std::sqrt(w[4] * w[4] + w[5] * w[5] + w[6] * w[6]), 1), "camber keeps the wheel's size");
                        placed(2 - axle, 100, w);
                        Check(Near(w[1], m[1], 1e-5f) && Near(w[13], m[13], 1e-5f), "the other axle's camber changes nothing");
                        for (const u32 percent : {0u, 100u}) {
                            Check(Near(placed(5 + axle, percent, w).low, ground, 0.002f), "a bigger or smaller wheel stands on the ground");
                            placed(3 + axle, percent, w);
                            Check(Near(std::abs(w[12]), percent ? 0.88f : 0.72f), "track width moves the wheel out and in");
                            Check(Near(placed(0, percent, w).low, ground - (percent ? 0.1f : -0.1f), 0.002f), "ride height is the wheels' way from the body");
                        }
                    }
}

void Notes()
{
    const auto tone = [](u32 percent) { return NoteOf({percent, 50, 50, 50}).tone; };
    Check(tone(0) == -1 && tone(50) == 0 && tone(100) == 1, "the tone");
    const auto volume = [](u32 percent) { return NoteOf({50, 50, 50, percent}).volume; };
    Check(volume(0) == 0 && Near(volume(25), 0.5f) && volume(50) == 1 && Near(volume(75), 2) && Near(volume(100), 3), "the volume");
}

// the stand-in: 16 vehicles and their sounds laid out like in the game's memory, and a loader that takes a few frames
constexpr u32 kSounds = 16, kSoundBytes = 464, kVehicleBytes = 7232, kFirst = 12368;
template <class T> T& At(void* base, size_t off) { return *reinterpret_cast<T*>(static_cast<u8*>(base) + off); }

struct Res {
    alignas(8) u8 head[64] = {}, data[256] = {};
    Res() { At<u8*>(head, 40) = data; }
};
alignas(16) u8 g_vehicles[kFirst + kVehicleBytes * kSounds], g_sounds[kSoundBytes * kSounds], g_all[0x700];
u8** const g_cars = reinterpret_cast<u8**>(g_all);
u8* Vehicle(u32 k) { return g_vehicles + kFirst + kVehicleBytes * k; }
u8* Sound(u32 k) { return g_sounds + kSoundBytes * k; }

// the sound sets of three addon cars (the first has a turbo) and of the files you can pick (the first two have one)
Res g_specs[3], g_own[3], g_other[4], g_engines[7], g_turbos[3];
struct Job {
    void* request;
    GameRef* out;
    u32 whose, frames;
    bool unload;
};
std::vector<Job> g_jobs;
std::set<u32> g_in;      // whose sounds are in memory
std::string g_path;
GameRef* g_out;
const u32 kOther[] = {111, 222, 333, 444};   // the last one doesn't have an engine in its file
bool g_dead = false;     // a sound used a file that wasn't in memory
bool g_stuck = false;    // the player's car had no sound after a frame, and the game doesn't let it drive then

u8* SetOf(u32 vehicle)
{
    const GameRef& r = At<GameRef>(Sound(vehicle), 0x1C);
    return At<u8*>(r.res, 40) + r.off;
}
bool Plays(u32 vehicle, const Res& r, u32 part) { return At<u8*>(SetOf(vehicle), part) == r.head; }
// which car's engine a vehicle's sound was started from, 0 for stock
u32 WhoseSound(u32 vehicle)
{
    for (int k = 0; k < 4; ++k)
        if (Plays(vehicle, g_engines[3 + k], 72))
            return kOther[k];
    return 0;
}

int __fastcall NewRequest(void* r, void*) { return At<u32>(r, 4) = 3, 0; }
int __fastcall Ask(void*, void*, const char* path, u32 id, u32, u32 pool, u32, GameRef* out, u32)
{
    unsigned n = 0;
    std::sscanf(path, "VEHICLES\\SND_%u.BNDL", &n);
    Check(id == Crc32(Fmt("%u_vehiclesound", n)) && pool == 10, "it asks for the sound set of the car");
    return g_path = path, g_out = out, 0;
}
std::vector<std::pair<std::string, u32>> g_taken;   // for one request
int __fastcall Take(void*, void*, const char* stream, u32 pool) { return g_taken.push_back({stream, pool}), 0; }
int __fastcall Give(void*, void*, const char* path, u32) { return g_path = path, 0; }
void Submit(void* r, bool unload)
{
    unsigned n = 0;
    std::sscanf(g_path.c_str(), "VEHICLES\\SND_%u.BNDL", &n);
    At<u32>(r, 4) = 2;
    g_jobs.push_back({r, g_out, n, 5, unload});
}
int __fastcall LoadIt(void* r, void*)
{
    Check(g_taken == decltype(g_taken){{"SOUND", 10}, {"SOUNDGLOBAL", 8}}, "it asks for the streams a sound file has (tuning.py), each once");
    g_taken.clear();
    return Submit(r, false), 0;
}
int __fastcall UnloadIt(void* r, void*) { return Submit(r, true), 0; }

// the game's effects for car sounds. The player's car has one supply, and the others share another
struct Supply {
    const void* const* table;
    int out = 0;
};
Supply g_supplies[2];
int g_most = 0;   // out at a time
int __fastcall Nothing(void*, void*, u32, u32, u32, u32) { return 0; }
std::vector<float> g_gains;   // that a car's engine got in the mixer. The first is the player's, the second is everybody
                              // else's
void __fastcall PlayersGain(void*, void*, GameRef, int, float gain, int) { g_gains.push_back(gain); }
void __fastcall EffectGain(void*, void*, float gain) { g_gains.push_back(-gain); }
void* __fastcall Take1(Supply* s, void*)
{
    static const void* const kEffect[] = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, (const void*)&Nothing,
                                          nullptr, nullptr, nullptr, (const void*)&EffectGain};
    static const void* effects[256][32];
    static int next = 0;
    g_most = std::max(g_most, ++s->out);
    const void** e = effects[next++ % 256];
    e[0] = kEffect;
    return e;
}
int __fastcall Give1(Supply* s, void*, void*) { return --s->out; }
const void* const kSupplyTable[] = {nullptr, nullptr, (const void*)&Take1, (const void*)&Give1};

char __fastcall Start(u8* sound, void*, void* mix, void* voices, u8* effects, u8* car, GameRef from, u8* audio, u8* spare)
{
    const u32 k = (sound - g_sounds) / kSoundBytes;
    const bool players = car[0x1C18] != 0;
    Check(car == Vehicle(k) && audio == g_cars[7] && spare == g_cars[9], "a start gets what the game's do");
    Check(mix == g_all + (players ? 0x28 : 952) && voices == g_all + (players ? 0x580 : 1432) && effects == g_cars[players ? 3 : 4],
          "the player's sound gets the player's mixers");
    if (At<u32>(sound, 0xE0) == 1) {
        At<GameRef>(sound, 0x1C) = from;
        At<u8*>(sound, 420) = car;
        At<u32>(sound, 0xE0) = 3;
    }
    return 1;
}
char __fastcall Stop(u8* sound, void*, char fade)
{
    u32& state = At<u32>(sound, 0xE0);
    state = state >= 6 || !fade ? 1 : state < 4 ? 4 : state + 1;
    return state == 1;
}
// starts every car's sound except the player's, like the game does (UseGame)
char __fastcall Cars(u8** cars, void*, int player)
{
    for (u32 k = 0; player >= 0 && k < kSounds; ++k) {
        u8 *sound = Sound(k), *car = Vehicle(k);
        const u32 state = At<u32>(sound, 0xE0);
        if (state >= 4)
            Stop(sound, nullptr, 1);
        else if (car[24] && !car[0x1C18] && state != 3)
            StartSound(sound, nullptr, g_all + 952, g_all + 1432, cars[4], car, At<GameRef>(car, 0x1890), cars[7], cars[9]);
        else if (!car[24] && state == 3)
            Stop(sound, nullptr, 1);
    }
    return 1;
}

// puts the player in a car, which starts its sound (0x593AC0)
void Enter(int player)
{
    for (int k = 0; k < 3; ++k) {
        if (Vehicle(k)[0x1C18] && k != player)
            StopSound(Sound(k), nullptr, 0);
        Vehicle(k)[0x1C18] = k == player;
    }
    StopSound(Sound(player), nullptr, 0);
    StartSound(Sound(player), nullptr, g_all + 0x28, g_all + 0x580, g_cars[3], Vehicle(player), At<GameRef>(Vehicle(player), 0x1890),
               g_cars[7], g_cars[9]);
}

void Frames(int count, int player)
{
    while (count--) {
        for (size_t k = 0; k < g_jobs.size();) {
            Job& j = g_jobs[k];
            if (--j.frames) {
                ++k;
                continue;
            }
            if (j.unload) {
                g_in.erase(j.whose);
            } else {
                g_in.insert(j.whose);
                for (int o = 0; o < 4; ++o)
                    if (kOther[o] == j.whose)
                        *j.out = {g_other[o].head, 16};
            }
            At<u32>(j.request, 4) = 0;
            g_jobs.erase(g_jobs.begin() + k);
        }
        CarSoundsHook(g_cars, nullptr, player);
        if (player >= 0 && Vehicle(player)[24])
            g_stuck = g_stuck || At<u32>(Sound(player), 0xE0) != 3;
        for (u32 k = 0; k < kSounds; ++k)
            if (At<u32>(Sound(k), 0xE0) != 1)
                if (const u32 whose = WhoseSound(k))
                    g_dead = g_dead || !g_in.count(whose);
    }
}

// which car's sound a vehicle plays, 0 for stock and ~0 for none
u32 Plays(u32 vehicle) { return At<u32>(Sound(vehicle), 0xE0) == 3 ? WhoseSound(vehicle) : ~0u; }

void Lay()
{
    g_cars[0] = g_vehicles;
    g_cars[1] = g_sounds;
    for (int k = 0; k < 2; ++k)
        g_supplies[k].table = kSupplyTable, g_cars[3 + k] = reinterpret_cast<u8*>(&g_supplies[k]);
    for (u32 k = 0; k < kSounds; ++k)
        At<u32>(Sound(k), 0xE0) = 1;
    for (int k = 0; k < 3; ++k) {   // three add-on cars: 1001, 1002, 1003
        At<u32>(g_specs[k].data, 32 + kSpecCar) = 1001 + k;
        At<GameRef>(g_own[k].data, 72) = {g_engines[k].head, 0};
        u8* car = Vehicle(k);
        car[24] = car[25] = 1;
        At<GameRef>(car, 0x184) = {g_specs[k].head, 32};
        At<GameRef>(car, 0x1890) = {g_own[k].head, 0};
        At<GameRef>(car, 0xD0) = {g_specs[k].head, 0};   // what else 0x5951C0 checks: that it's a car with a sound you
                                                         // can hear
        At<GameRef>(car, 3096) = {g_specs[k].head, 0};
        g_specs[k].data[116] = 1;
    }
    for (int k = 0; k < 3; ++k)
        At<GameRef>(g_other[k].data, 16 + 72) = {g_engines[3 + k].head, 0};
    At<GameRef>(g_own[0].data, 88) = {g_turbos[0].head, 0};
    for (int k = 0; k < 2; ++k)
        At<GameRef>(g_other[k].data, 16 + 88) = {g_turbos[1 + k].head, 0};
}

float g_wheelAt = 0;
void __fastcall SeeWheel(u8*, void*, u32, float, const float* place) { g_wheelAt = place[12]; }

// two cars with the same number that stand differently online
void Stances()
{
    static Res spec;
    alignas(16) static u8 draw[0x2B0];
    At<u32>(spec.data, kSpecCar) = 1001;
    spec.data[0x13] = 4;
    At<GameRef>(draw, 0x260) = {spec.head, 0};
    g_wheel = SeeWheel;
    const auto at = [&](u32 vehicle) {
        const float place[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0.8f, 0.3f, 1.3f, 1};
        At<u32>(draw, 0x29C) = vehicle;
        WheelHook(draw, nullptr, 0, 0, place);
        return g_wheelAt;
    };
    const auto wide = [](u32 percent) { return StanceOf({50, 0, 0, percent, 50, 50, 50}); };
    SetStance(1001, wide(100));
    Check(Near(at(0), 0.88f) && Near(at(1), 0.88f) && Near(at(99), 0.88f), "offline every copy of a car has your stance");
    SetStance(kVehicleKeys + 0, wide(100));
    SetStance(kVehicleKeys + 1, wide(0));
    g_byVehicle = true;
    Check(Near(at(0), 0.88f) && Near(at(1), 0.72f) && Near(at(2), 0.8f) && Near(at(99), 0.8f), "online it goes by who's driving");
    g_byVehicle = false;
}

// online, where two people can have the same car
void Others()
{
    At<u32>(g_specs[1].data, 32 + kSpecCar) = 1001;
    SetSound(1001, 222);
    SetSound(kVehicleKeys + 0, 111);
    SetSound(kVehicleKeys + 1, 333);
    SetSound(kVehicleKeys + 2, 0);
    g_byVehicle = true;
    Enter(0);
    Frames(30, 0);
    Check(Plays(0) == 111 && Plays(1) == 333 && Plays(2) == 0, "online the same car has two different sounds");
    Check(At<GameRef>(Vehicle(1), 0x1890) == GameRef{g_own[1].head, 0}, "and the vehicle keeps its stock one for later");
    SetSound(kVehicleKeys + 1, 111);
    Frames(20, 0);
    Check(Plays(0) == 111 && Plays(1) == 111, "two cars can share one");
    StopSound(Sound(1), nullptr, 0);   // it got too far away, then came back
    Frames(2, 0);
    Check(Plays(1) == 111, "a car that gets closer starts with the right one");
    SetSound(kVehicleKeys + 1, 444);
    Frames(40, 0);
    Check(Plays(1) == 0, "a broken file leaves it stock");
    SetSound(kVehicleKeys + 1, 0);
    g_byVehicle = false;
    Frames(40, 0);
    Check(Plays(0) == 222 && Plays(1) == 0, "offline again");
    SetSound(1001, 0);
    for (int k = 0; k < 40; ++k)
        Frames(1, 0), Sleep(60);
    Check(Plays(0) == 0 && g_in.empty(), "and nothing stays in memory");
    At<u32>(g_specs[1].data, 32 + kSpecCar) = 1002;
}

void Swap()
{
    Enter(0);
    Frames(10, 0);
    Check(Plays(0) == 0 && Plays(1) == 0 && g_in.empty(), "without a choice every car has its own sound");
    SetSound(1001, 111);
    Frames(30, 0);
    Check(Plays(0) == 111, "the player's car gets the sound");
    Check(Plays(0, g_turbos[0], 88), "a car with a turbo keeps it");
    Check(Plays(1) == 0 && Plays(2) == 0, "the others keep theirs");
    SetSound(1001, 222);
    SetSound(1001, 333);
    SetSound(1001, 222);
    Frames(30, 0);
    Check(Plays(0) == 222, "a change goes to the next sound");
    for (int k = 0; k < 12; ++k) {
        SetSound(1001, kOther[k % 3]);
        Frames(2, 0);
    }
    for (int k = 0; k < 40; ++k)
        Frames(1, 0), Sleep(60);
    Check(Plays(0) == 333, "many quick changes end with the last");
    Check(g_in == std::set<u32>{333}, "sounds that aren't used any more are unloaded");
    SetSound(1001, 444);
    Frames(40, 0);
    Check(Plays(0) == 0, "a file without an engine sound gives the car its own back");
    SetSound(1001, 111);
    Frames(30, 0);
    Enter(1);
    Frames(20, 1);
    Check(Plays(1) == 0, "the next car has its own sound");
    SetSound(1002, 0);
    SetSound(1001, 111);
    Enter(0);
    Frames(20, 0);
    Check(Plays(0) == 111, "a car the player comes back to has the chosen sound");
    SetSound(1001, 0);
    Frames(20, 0);
    Check(Plays(0) == 0 && Plays(0, g_turbos[0], 88), "the car's own sound comes back");
    SetSound(1003, 222);
    Enter(2);
    for (int k = 0; k < 45; ++k)   // has to wait until one of the three before it can go
        Frames(1, 2), Sleep(60);
    Check(Plays(2) == 222, "each car has its choice");
    Check(Plays(2, g_turbos[2], 88), "a car without a turbo gets the sound's");
    Vehicle(2)[24] = Vehicle(2)[25] = Vehicle(2)[0x1C18] = 0;   // it got unloaded (0x595520)
    StopSound(Sound(2), nullptr, 0);
    for (int k = 0; k < 25; ++k)
        Frames(1, -1), Sleep(60);
    Enter(0);
    Frames(20, 0);
    for (int k = 0; k < 25; ++k)
        Frames(1, 0), Sleep(60);
    Check(g_in.empty() && g_jobs.empty(), "all is unloaded when the car is gone");
    Check(!g_stuck, "the player's car has a sound in every frame, so it can drive");
    Check(!g_dead, "no sound plays from a file that isn't in memory");
}

// This uses the game's functions in a memory image: 0x5951C0, 0x58C3F0, 0x57D920, 0x575130, 0x575200 and what they
// call.
u8* const kImage = reinterpret_cast<u8*>(0x400000);
constexpr u32 kImageSize = 0xDE0000;
u8 g_clock[64], g_soundData[45700], g_soundRoot[8];
Res g_settings;
std::vector<GameRef> g_played;

// the mixer channels of the player's car. Each one has the game's peak filter with the id we ask for
struct Filters {
    struct Filter {
        u32 channel, id;
        alignas(4) u8 data[40];
    };
    struct Channel {
        const void* const* table;
        u32 id;
    };
    std::vector<std::unique_ptr<Filter>> filters;
    std::vector<std::unique_ptr<Channel>> channels;
    u8* Of(u32 channel, u32 id)
    {
        for (const auto& f : filters)
            if (f->channel == channel && f->id == id)
                return f->data;
        filters.push_back(std::make_unique<Filter>(Filter{channel, id, {}}));
        At<u32>(filters.back()->data, 0) = 0x10349EC;
        reinterpret_cast<char(__fastcall*)(u8*, void*)>(0xAC2F90)(filters.back()->data, nullptr);
        return filters.back()->data;
    }
} g_filters;
u8* __fastcall FindFilter(Filters::Channel* c, void*, u32 id) { return g_filters.Of(c->id, id); }
int __fastcall FindChannel(void* channels, void*, u32 id, int vehicle)
{
    static const void* table[20];
    table[19] = (const void*)&FindFilter;
    if (vehicle != -1)
        return -1;
    g_filters.channels.push_back(std::make_unique<Filters::Channel>(Filters::Channel{table, id}));
    static std::vector<Filters::Channel*> all;
    all.push_back(g_filters.channels.back().get());
    At<Filters::Channel**>(channels, 4) = all.data();
    return static_cast<int>(all.size()) - 1;
}
u32 g_mixed = 0;
void __fastcall Mixed(void*, void*) { ++g_mixed; }

int __fastcall Play(void*, void*, GameRef what, int) { return g_played.push_back(what), 1; }
void* __fastcall Clock(void*, void*) { return g_clock; }
int __cdecl None(int) { return 0; }

void Patch(u32 at, const void* to)
{
    u8* p = reinterpret_cast<u8*>(at);
    *p = 0xE9;
    At<u32>(p, 1) = reinterpret_cast<u32>(to) - at - 5;
}

void UseGame()
{
    Patch(0x46EE00, (const void*)&Clock);
    Patch(0x573A90, (const void*)&None);   // whether a car is one that has no sound
    Patch(0x570A40, (const void*)&None);
    Patch(0x586550, (const void*)&Play);
    Patch(0x4B8D90, (const void*)&PlayersGain);
    At<float>(g_clock, 16) = At<float>(g_clock, 20) = 1;
    At<u8*>(g_soundRoot, 4) = g_soundData;
    At<GameRef>(g_soundData, 45680) = {g_settings.head, 0};
    static u8 settings[320];
    static GameRef channels[3];   // the player's engine and exhaust in the mixer
    At<u8*>(g_settings.head, 40) = settings;
    At<float>(settings, 176) = 3;
    At<GameRef*>(settings, 112) = channels;
    At<u16>(settings, 292) = 3;
    *reinterpret_cast<u8**>(0x10EDB08) = g_soundRoot;
    static GameRef loop[7], whine[3], effects[14];
    for (GameRef& e : effects)
        e = {g_settings.head, 0};
    static Res sounds[10];
    for (int k = 0; k < 7; ++k) {
        loop[k] = {sounds[k].head, 0};
        // an engine's record is bigger than a Res: 104 its sounds, 108 its effects, 258 and 259 how many
        static u8 records[7][512];
        At<u8*>(g_engines[k].head, 40) = records[k];
        At<GameRef*>(records[k], 104) = &loop[k];
        At<GameRef*>(records[k], 108) = effects;
        records[k][258] = 1;
        records[k][259] = 14;   // the most any car has
        At<float>(records[k], 160) = 1.5f;
    }
    for (int k = 0; k < 3; ++k) {
        whine[k] = {sounds[7 + k].head, 0};
        At<GameRef*>(g_turbos[k].data, 64) = &whine[k];
        g_turbos[k].data[84] = 1;
    }
    g_carSounds = reinterpret_cast<CarSoundsFn>(0x5951C0);
    StartSound = reinterpret_cast<StartSoundFn>(0x58C3F0);
    StopSound = reinterpret_cast<StopSoundFn>(0x57D920);

    Lay();
    Enter(0);
    StopSound(Sound(0), nullptr, 1);
    for (int k = 0; k < 100; ++k)
        g_carSounds(g_cars, nullptr, 0);
    Check(At<u32>(Sound(0), 0xE0) == 1 && At<u32>(Sound(1), 0xE0) == 3, "the game starts the other cars' sounds, not the player's");
    Enter(0);
    SetSound(1001, 111);
    Frames(3, 0);
    g_played.clear();
    Frames(5, 0);
    Check(g_played.size() == 2 && g_played[0].res == sounds[3].head && g_played[1].res == sounds[7].head,
          "it plays the chosen engine and the car's turbo, once");
    g_engineGain = reinterpret_cast<EngineGainFn>(0x575130);
    const auto gains = [](u32 vehicle, u32 engine) {
        g_gains.clear();
        EngineGainHook(Sound(vehicle), nullptr, {g_engines[engine].head, 0});
        return g_gains;
    };
    using Gains = std::vector<float>;
    Check(gains(0, 3) == Gains(3, 1.5f) && gains(1, 1) == Gains(1, -1.5f), "a car without a choice is as loud as in the game");
    SetNote(1001, NoteOf({50, 50, 50, 100}));
    SetNote(1002, NoteOf({50, 50, 50, 25}));
    Check(gains(0, 3) == Gains(3, 4.5f) && gains(1, 1) == Gains(1, -0.75f), "the volume, in the player's car and in others");
    // the filters
    static const void* const holder[] = {nullptr, (const void*)&FindChannel};
    static const void* holders[2] = {holder};
    const void** const before = At<const void**>(Sound(0), 416);
    At<const void**>(Sound(0), 416) = holders;
    g_setFilter = reinterpret_cast<SetFilterFn>(0x575200);
    g_mix = Mixed;
    ChannelOf = reinterpret_cast<ChannelFn>(0xAB6720);
    const auto filter = [&gains](u32 percent, float frequency, u16 kind = 1) {
        SetNote(1001, NoteOf({percent, 50, 50, 50}));
        g_filters.filters.clear();   // the next frame
        gains(0, 3);
        const u32 channel = 0x7348D;
        const FilterSetting s = {{}, &channel, 0, 0x73495, frequency, kind};
        u32 last[4] = {};
        SetFilterHook(Sound(0), nullptr, &s, &last[0], &last[1], &last[2], &last[3]);
        const u32 before = g_mixed;
        MixHook(nullptr, nullptr);
        Check(g_mixed == before + 1, "the game's mixing goes on");
        return At<std::array<float, 3>>(g_filters.Of(channel, 0x73495), 24);
    };
    using Set = std::array<float, 3>;
    const auto end = [](u32 channel) { return At<Set>(g_filters.Of(channel, 0x1C045C), 24); };
    const Set untouched = {96000, 1, 3};
    Check(filter(50, 1000) == Set{1000, 1, 3} && end(0x73504) == untouched && end(0xB381C) == untouched, "the stock tone");
    Check(filter(0, 1000) == Set{500, 1, 3} && end(0x73504) == Set{5000, 0.25f, 0.2f} && end(0xB381C) == end(0x73504), "a deep tone");
    Check(filter(100, 1000) == Set{2000, 1, 3} && end(0x73504) == Set{5000, 4, 0.2f} && end(0xB381C) == end(0x73504), "a sharp tone");
    Check(filter(100, 2, 0) == Set{96000, 2, 3} && filter(100, 2, 2) == Set{96000, 1, 2} && filter(100, 200) == Set{200, 1, 3},
          "a tone moves nothing but the ring");
    SetNote(1001, NoteOf({100, 50, 50, 50}));
    Check(Near(gains(0, 3)[0], 1.5f / 1.3f), "a sharp tone is no louder");
    MixHook(nullptr, nullptr);
    SetNote(1002, NoteOf({0, 50, 50, 50}));
    g_filters.filters.clear();
    gains(1, 1);
    MixHook(nullptr, nullptr);
    Check(g_filters.filters.empty(), "another car's tone leaves the player's channels alone");
    At<const void**>(Sound(0), 416) = before;
    SetNote(1001, {});
    SetNote(1002, {});
    Check(gains(0, 3) == Gains(3, 1.5f) && At<float>(At<u8*>(g_engines[3].head, 40), 160) == 1.5f, "back to stock");
    SetSound(1001, 0);
    for (int k = 0; k < 25; ++k)
        Frames(1, 0), Sleep(60);
}

bool LoadGame(const char* path)
{
    FILE* f = std::fopen(path, "rb");
    return f && std::fread(kImage, 1, kImageSize, f) > 0xD00000 && !std::fclose(f);
}

// The game's image needs an address that this program might already be using, so start a second process that has it
// free from the beginning.
int WithGame(char** argv)
{
    if (GetEnvironmentVariableA("TUNING_TEST", nullptr, 0)) {
        if (!LoadGame(argv[1]))
            return std::puts("cannot read the image"), 2;
        return -1;
    }
    SetEnvironmentVariableA("TUNING_TEST", "1");
    STARTUPINFOA si = {sizeof(si)};
    PROCESS_INFORMATION pi;
    DWORD code = 2;
    if (!CreateProcessA(nullptr, GetCommandLineA(), nullptr, nullptr, TRUE, CREATE_SUSPENDED, nullptr, nullptr, &si, &pi))
        return 2;
    if (VirtualAllocEx(pi.hProcess, kImage, kImageSize, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE) != kImage) {
        TerminateProcess(pi.hProcess, 2);
        return std::puts("no room for the image"), 2;
    }
    ResumeThread(pi.hThread);
    if (WaitForSingleObject(pi.hProcess, 120000) == WAIT_TIMEOUT)
        TerminateProcess(pi.hProcess, 2);
    GetExitCodeProcess(pi.hProcess, &code);
    return code;
}

}  // namespace

int main(int argc, char** argv)
{
    const bool game = argc > 1;
    if (const int done = game ? WithGame(argv) : -1; done >= 0)
        return done;
    Bundles = {NewRequest, Ask, Take, LoadIt, NewRequest, Give, UnloadIt, {g_cars, g_cars, g_cars}, g_cars};
    if (game) {
        UseGame();
    } else {
        Wheels();
        Stances();
        Notes();
        g_carSounds = Cars;
        StartSound = Start;
        StopSound = Stop;
        Lay();
    }
    Others();
    Swap();
    if (game)
        Check(g_supplies[0].out == 14 && g_most <= 28, "a swap gives its effects back");
    std::puts(g_failed ? "tests failed" : game ? "all tests passed with the game's functions" : "all tests passed");
    std::fflush(stdout);
    if (game)
        TerminateProcess(GetCurrentProcess(), g_failed != 0);   // the image gets in the way of exiting normally
    return g_failed != 0;
}
