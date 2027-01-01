// Gives the car you're driving a different car's engine sound, and online everybody else's too. It loads that sound
// next to the stock one and restarts the car's sound from it. It takes a second and there's no loading screen. The car
// keeps its turbo or supercharger.
#pragma once

#include "tuning.hpp"

// The file with a car's sound, relative to the game's folder. The converter makes sure every car in the menu has one.
inline std::string SoundFile(u32 whose) { return Fmt("VEHICLES\\SND_%u.BNDL", whose); }

// which streams of a car file it has, and the game's memory pools for them
struct SoundStream {
    const char* name;
    u32 pool;
};
constexpr SoundStream kSoundStreams[] = {{"SOUND", 10}, {"SOUNDGLOBAL", 8}};

// for the running game. You can call it any time. key: KeyOf. whose: 0 for stock
void SetSound(u32 key, u32 whose);

using CarSoundsFn = char(__fastcall*)(u8** cars, void*, int player);   // 0x5951C0, once a frame. Starts and stops the
                                                                       // sounds of every car except the player's
using StartSoundFn = char(__fastcall*)(u8* sound, void*, void* mix, void* voices, u8* effects, u8* car, GameRef from, u8* audio,
                                       u8* spare);   // 0x58C3F0
using StopSoundFn = char(__fastcall*)(u8* sound, void*, char fade);    // 0x57D920. Without a fade it turns off right away
extern CarSoundsFn g_carSounds;
extern StartSoundFn StartSound;
extern StopSoundFn StopSound;
char __fastcall CarSoundsHook(u8** cars, void*, int player);

// the game's bundle loader, which runs on a separate thread
struct BundleCalls {
    int(__fastcall* newLoad)(void* load, void*);                     // 0xAD8C70
    int(__fastcall* ask)(void* load, void*, const char* path, u32 idLow, u32 idHigh, u32 pool, u32, GameRef* out, u32);   // 0xADCE40
    int(__fastcall* takeStream)(void* loadList, void*, const char* stream, u32 pool);   // 0x5619C0
    int(__fastcall* load)(void* load, void*);                        // 0xADB430
    int(__fastcall* newUnload)(void* unload, void*);                 // 0xAD7A80
    int(__fastcall* give)(void* unload, void*, const char* path, u32);   // 0xADB6C0
    int(__fastcall* unload)(void* unload, void*);                    // 0xAD9770
    const void *loadTables[3], *unloadTable;                         // 0xF99700, 0xF98EF8, 0xF98DB0; 0xF98DAC
};
extern BundleCalls Bundles;
