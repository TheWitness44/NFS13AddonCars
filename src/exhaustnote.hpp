// Changes the exhaust note of any car, with any engine sound. The game runs the recordings through filters. Every
// engine sound has settings for those, and the game gives them to the mixer every frame along with how loud the
// engine and exhaust are. We change them on the way there. Every car's sound also asks how loud the pops and the
// turbo are, and we change those answers too.
#pragma once

#include "tuning.hpp"

struct ExhaustNote {
    float tone = 0;   // -1 deep to 1 sharp
    float pops = 1, turbo = 1, volume = 1;   // times as loud
};
ExhaustNote NoteOf(const std::array<u32, kNoteCount>& percent);

// for the running game. You can call it any time and hear it right away. key: KeyOf
void SetNote(u32 key, const ExhaustNote& n);
using GainFn = char(__cdecl*)(u8* sound, float* out, int);       // 0x5A2260...
enum NoteGain : u32 { kPopGain, kGurgleGain, kTurboGain, kBlowOffGain, kNoteGains };
extern GainFn g_gain[kNoteGains];
using EngineGainFn = char(__fastcall*)(u8* sound, void*, GameRef engine);   // 0x575130, runs for every car's sound every
                                                                            // frame
extern EngineGainFn g_engineGain;
struct FilterSetting {   // of an engine sound
    u8 head[12];
    const u32* channel;   // in the mixer. Its id comes first
    u32 off, filter;
    float value;
    u16 kind;   // 1 frequency, 2 Q, 0 gain
};
using SetFilterFn = void(__fastcall*)(u8* sound, void*, const FilterSetting* s, void*, void*, void*, void*);   // 0x575200, runs for each of them after the gain
extern SetFilterFn g_setFilter;
using MixFn = void(__fastcall*)(void* mixer, void*);   // 0x4B8580, once a frame. It's the last thing before the filters
                                                       // get their settings
extern MixFn g_mix;
using ChannelFn = u8*(__fastcall*)(void* channels, void*, u32 id, int vehicle);   // 0xAB6720; vehicle: -1 for the player's
extern ChannelFn ChannelOf;
template <u32 Gain> char __cdecl GainHook(u8* sound, float* out, int k);
char __fastcall EngineGainHook(u8* sound, void*, GameRef engine);
void __fastcall SetFilterHook(u8* sound, void*, const FilterSetting* s, void* a, void* b, void* c, void* d);
void __fastcall MixHook(void* mixer, void*);
