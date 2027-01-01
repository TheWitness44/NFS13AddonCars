#include "exhaustnote.hpp"

#include <cmath>
#include <utility>

// The sound of a car on the road (addresses for NFS13.exe 1.5): +416 the mixer's channels, +420 the car. A car: +388
// its graphics spec, +7192 whether it's the player's. An engine sound: +160 how loud it is, 0.8 to 1.6 on the game's
// cars.
constexpr u32 kSoundChannels = 416, kSoundCar = 420, kCarSpec = 388, kIsPlayers = 7192, kEngineGain = 160;

// The filter at the end of the player's exhaust and engine channels, which makes one frequency louder or quieter. The
// game only uses it for the echo in tunnels. Function 19 of a channel finds a filter by its id. A filter: +24
// frequency, gain (as a multiplier) and Q until the next frame, +36 a byte for each of them that says if it's set.
constexpr u32 kEndChannels[] = {0x73504, 0xB381C}, kEndFilter = 0x1C045C;
constexpr u32 kFindFilter = 19, kFilterSet = 24, kFilterIsSet = 36;
using FindFilterFn = u8*(__fastcall*)(u8* channel, void*, u32 id);

namespace {

ByCar<ExhaustNote> g_notes;
u8* g_playersSound = nullptr;   // only if it has a tone, from when the gain is set until the same frame is mixed
float g_playersTone = 0;

const ExhaustNote* NoteOf(const u8* sound)
{
    const u8* car = sound ? *reinterpret_cast<const u8* const*>(sound + kSoundCar) : nullptr;
    const u8* spec = car ? SpecAt(car + kCarSpec) : nullptr;
    return spec ? g_notes.Find(KeyOf(*reinterpret_cast<const u32*>(spec + kSpecCar), VehicleAt(car))) : nullptr;
}

// makes everything from about 1000 Hz up quieter or louder, by 12 dB at most
void SetEndFilters(u8* sound, float tone)
{
    const float set[] = {5000, std::pow(4.0f, tone), 0.2f};
    for (const u32 id : kEndChannels) {
        u8* channel = ChannelOf(*reinterpret_cast<void**>(sound + kSoundChannels), nullptr, id, -1);
        u8* filter = channel ? (*reinterpret_cast<FindFilterFn**>(channel))[kFindFilter](channel, nullptr, kEndFilter) : nullptr;
        if (!filter)
            continue;
        std::memcpy(filter + kFilterSet, set, sizeof set);
        std::memset(filter + kFilterIsSet, 1, 3);
    }
}

}  // namespace

GainFn g_gain[kNoteGains];
EngineGainFn g_engineGain;
SetFilterFn g_setFilter;
MixFn g_mix;
ChannelFn ChannelOf;

ExhaustNote NoteOf(const std::array<u32, kNoteCount>& percent)
{
    // 3x sounds about twice as loud, and the game's limiters keep it from clipping
    const float volume = percent[3] <= 50 ? percent[3] / 50.0f : 1 + (percent[3] - 50) / 25.0f;
    return {(static_cast<int>(percent[0]) - 50) / 50.0f, percent[1] / 50.0f, percent[2] / 50.0f, volume};
}

void SetNote(u32 key, const ExhaustNote& n) { g_notes.Set(key, n); }

template <u32 Gain> char __cdecl GainHook(u8* sound, float* out, int k)
{
    const char r = g_gain[Gain](sound, out, k);
    if (const ExhaustNote* n = r ? NoteOf(sound) : nullptr)
        *out *= Gain == kTurboGain || Gain == kBlowOffGain ? n->turbo : n->pops;
    return r;
}

char __fastcall EngineGainHook(u8* sound, void*, GameRef engine)
{
    const ExhaustNote* n = NoteOf(sound);
    if (!n || (n->volume == 1 && n->tone == 0))
        return g_engineGain(sound, nullptr, engine);
    if (n->tone != 0 && (*reinterpret_cast<const u8* const*>(sound + kSoundCar))[kIsPlayers])
        g_playersSound = sound, g_playersTone = n->tone;
    // It only reads the gain from the engine sound, so that's all we give it. A deep tone comes out quieter and a
    // sharp one louder, and this evens that out.
    const float gain = n->volume * std::pow(1.3f, -n->tone) *
                       *reinterpret_cast<const float*>(SpecAt(reinterpret_cast<const u8*>(&engine)) + kEngineGain);
    u8 data[kEngineGain + sizeof gain] = {}, res[kResData + sizeof(u8*)] = {};
    std::memcpy(data + kEngineGain, &gain, sizeof gain);
    const u8* at = data;
    std::memcpy(res + kResData, &at, sizeof at);
    return g_engineGain(sound, nullptr, {res, 0});
}

void __fastcall SetFilterHook(u8* sound, void*, const FilterSetting* s, void* a, void* b, void* c, void* d)
{
    FilterSetting own = *s;
    const ExhaustNote* n = NoteOf(sound);
    if (n && s->kind == 1 && s->value > 200)   // anything below that is the bass the game adds
        own.value *= std::exp2(n->tone);       // the ring of the pipes, up to an octave lower or higher
    g_setFilter(sound, nullptr, &own, a, b, c, d);
}

void __fastcall MixHook(void* mixer, void*)
{
    if (u8* sound = std::exchange(g_playersSound, nullptr))
        SetEndFilters(sound, g_playersTone);   // has to wait until now, because in a tunnel the game sets these after
                                               // the cars
    g_mix(mixer, nullptr);
}

template char __cdecl GainHook<kPopGain>(u8*, float*, int);
template char __cdecl GainHook<kGurgleGain>(u8*, float*, int);
template char __cdecl GainHook<kTurboGain>(u8*, float*, int);
template char __cdecl GainHook<kBlowOffGain>(u8*, float*, int);
