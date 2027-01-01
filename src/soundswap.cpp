#include "soundswap.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// The cars on the road (addresses for NFS13.exe 1.5). 0x5951C0 gets {the vehicles, their sounds}, 16 of each. A
// vehicle: +0x184 its graphics spec, +0x1890 the sound set that came with its file, +0x1C18 whether it's the
// player's. A sound: +0x1C the set it was started from, +0xE0 its state.
constexpr u32 kVehicles = 12368, kVehicleLoaded = 24, kVehicleSpec = 0x184, kVehicleSound = 0x1890,
              kVehiclePlayers = 0x1C18;
constexpr u32 kSoundSize = 464, kSoundFrom = 0x1C, kSoundState = 0xE0;
constexpr u32 kSoundOff = 1, kSoundPlays = 3;   // 2: starting, above 3: fading out
// The sound of the player's car has separate mixers, voices and effects. This is where 0x5951C0's cars has them, and
// what else you need to start one.
constexpr u32 kPlayersMix = 0x28, kPlayersVoices = 0x580, kPlayersEffects = 0xC;
constexpr u32 kOthersMix = 952, kOthersVoices = 1432, kOthersEffects = 0x10, kAudio = 0x1C, kSpare = 0x24;
// a sound set: 160 bytes, with references to the engine's sounds and the turbo's (null if it doesn't have them)
constexpr u32 kSetSize = 160, kSetEngine = 72, kSetTurbo = 88;
constexpr DWORD kKeep = 1000;   // ms after we last used a sound before its memory gets freed
constexpr u32 kBusy = 2;        // a request's state, at +4; 0: done

CarSoundsFn g_carSounds;
StartSoundFn StartSound;
StopSoundFn StopSound;
BundleCalls Bundles;

namespace {

template <class T> T& Field(void* base, u32 off) { return *reinterpret_cast<T*>(static_cast<u8*>(base) + off); }

// One for the sound that's playing, one for the next one, and one more in case you quickly change your mind. Online the
// two closest cars have a sound too. The loader writes into these.
struct LoadedSound {
    alignas(16) u8 load[128];
    alignas(16) u8 unload[64];
    GameRef from;
    enum { Free, Loading, Ready, Unloading } state = Free;
    u32 whose = 0;
    DWORD usedAt = 0;
};
LoadedSound g_loaded[6];
// The sound set we give each vehicle: the one you picked, but with the car's turbo, in a resource like the game has
// them.
struct MixedSet {
    u8 res[kResData + 4];
    alignas(16) u8 set[kSetSize];
    u32 whose;
};
MixedSet g_mixed[kMostVehicles];
ByCar<u32> g_choices;
std::set<u32> g_broken;   // their files didn't have a sound, so don't try again

void Load(LoadedSound& s, u32 whose)
{
    s.whose = whose;
    s.from = {};
    s.usedAt = GetTickCount();
    s.state = LoadedSound::Loading;
    std::memset(s.load, 0, sizeof(s.load));
    Field<const void*>(s.load, 0) = Bundles.loadTables[0];
    Field<const void*>(s.load, 0x10) = Bundles.loadTables[1];
    Field<const void*>(s.load, 0x38) = Bundles.loadTables[2];
    Bundles.newLoad(s.load, nullptr);
    Bundles.ask(s.load, nullptr, SoundFile(whose).c_str(), Crc32(Fmt("%u_vehiclesound", whose)), 0, kSoundStreams[0].pool, 0, &s.from, 0);
    for (const SoundStream& stream : kSoundStreams)   // ask for all of them, since the game can't skip one
        Bundles.takeStream(s.load + 0x10, nullptr, stream.name, stream.pool);
    Bundles.load(s.load, nullptr);
}

void Unload(LoadedSound& s)
{
    s.state = LoadedSound::Unloading;
    std::memset(s.unload, 0, sizeof(s.unload));
    Field<const void*>(s.unload, 0) = Bundles.unloadTable;
    Bundles.newUnload(s.unload, nullptr);
    Bundles.give(s.unload, nullptr, SoundFile(s.whose).c_str(), 0);
    Bundles.unload(s.unload, nullptr);
}

u8* SetAt(const GameRef& r)
{
    u8* data = r.res ? Field<u8*>(r.res, kResData) : nullptr;
    return data ? data + r.off : nullptr;
}

bool HasEngine(const GameRef& r)
{
    u8* set = SetAt(r);
    return set && Field<u32>(set, kSetEngine);
}

// Which of our sounds a vehicle is using. 0 if it's the stock one or it's off.
u32 WhoseSound(u8* sound, u32 vehicle)
{
    const bool ours = Field<u32>(sound, kSoundState) != kSoundOff && Field<GameRef>(sound, kSoundFrom).res == g_mixed[vehicle].res;
    return ours ? g_mixed[vehicle].whose : 0;
}

GameRef Mix(u32 vehicle, const LoadedSound& chosen, const GameRef& own)
{
    MixedSet& m = g_mixed[vehicle];
    std::memcpy(m.set, SetAt(chosen.from), kSetSize);
    if (const u8* set = SetAt(own); set && Field<GameRef>(const_cast<u8*>(set), kSetTurbo).res)
        std::memcpy(m.set + kSetTurbo, set + kSetTurbo, sizeof(GameRef));
    Field<u8*>(m.res, kResData) = m.set;
    m.whose = chosen.whose;
    return {m.res, 0};
}

// The game starts your sound once along with the car and never again, and it won't let a car drive if its sound isn't
// on (0x8F56D0). So we turn it off and right back on, the same way the game starts yours (0x593AC0) and the others'
// (0x5951C0).
void Restart(u8** cars, u32 vehicle, bool players, const GameRef& from)
{
    u8 *sound = cars[1] + kSoundSize * vehicle, *all = reinterpret_cast<u8*>(cars);
    StopSound(sound, nullptr, 0);
    StartSound(sound, nullptr, all + (players ? kPlayersMix : kOthersMix), all + (players ? kPlayersVoices : kOthersVoices),
               Field<u8*>(all, players ? kPlayersEffects : kOthersEffects),
               cars[0] + kVehicles + kVehicleSize * vehicle, from, Field<u8*>(all, kAudio), Field<u8*>(all, kSpare));
}

using Sounds = std::array<u32, kMostVehicles>;   // whose sound each vehicle should have, 0 for stock

// frees what nobody uses and loads what's missing, starting with the player's
void Keep(u8** cars, u32 player, const Sounds& wanted)
{
    const DWORD now = GetTickCount();
    for (LoadedSound& s : g_loaded) {
        if (s.state == LoadedSound::Loading && Field<volatile u32>(s.load, 4) != kBusy) {
            s.state = LoadedSound::Ready;
            if (!HasEngine(s.from)) {
                g_broken.insert(s.whose);
                s.from = {};
            }
        } else if (s.state == LoadedSound::Unloading && Field<volatile u32>(s.unload, 4) != kBusy) {
            s.state = LoadedSound::Free;
        } else if (s.state == LoadedSound::Ready) {
            bool used = false;
            for (u32 k = 0; k < kMostVehicles && !used; ++k)
                used = (wanted[k] == s.whose && !g_broken.count(s.whose)) || WhoseSound(cars[1] + kSoundSize * k, k) == s.whose;
            if (used)
                s.usedAt = now;
            else if (now - s.usedAt > kKeep)
                Unload(s);
        }
    }
    const auto load = [&](u32 whose) {
        LoadedSound* free = nullptr;
        for (LoadedSound& s : g_loaded) {
            if (s.whose == whose && (s.state == LoadedSound::Loading || s.state == LoadedSound::Ready))
                return;
            if (s.state == LoadedSound::Free)
                free = &s;
        }
        if (whose && free)
            Load(*free, whose);
    };
    if (player < kMostVehicles)
        load(wanted[player]);
    for (const u32 whose : wanted)
        load(whose);
}

const LoadedSound* Ready(u32 whose)
{
    for (const LoadedSound& s : g_loaded)
        if (s.state == LoadedSound::Ready && s.whose == whose && s.from.res)
            return &s;
    return nullptr;
}

}  // namespace

void SetSound(u32 key, u32 whose) { g_choices.Set(key, whose); }

char __fastcall CarSoundsHook(u8** cars, void*, int player)
{
    u8 *vehicles = cars[0] + kVehicles, *sounds = cars[1];
    g_vehicles = vehicles;
    Sounds choices = {}, wanted = {};
    for (u32 k = 0; k < kMostVehicles; ++k) {
        u8* vehicle = vehicles + kVehicleSize * k;
        const bool players = static_cast<int>(k) == player;
        if (!vehicle[kVehicleLoaded] || (!players && !g_byVehicle))
            continue;
        const u8* spec = SpecAt(vehicle + kVehicleSpec);
        const u32* whose = spec ? g_choices.Find(KeyOf(*reinterpret_cast<const u32*>(spec + kSpecCar), k)) : nullptr;
        choices[k] = whose && !g_broken.count(*whose) ? *whose : 0;
        // the game turns on the two closest ones, so the others don't need theirs loaded
        if (players || Field<u32>(sounds + kSoundSize * k, kSoundState) != kSoundOff)
            wanted[k] = choices[k];
    }
    Keep(cars, static_cast<u32>(player), wanted);

    std::vector<std::pair<GameRef*, GameRef>> own;
    for (u32 k = 0; k < kMostVehicles; ++k) {
        u8 *vehicle = vehicles + kVehicleSize * k, *sound = sounds + kSoundSize * k;
        GameRef& from = Field<GameRef>(vehicle, kVehicleSound);
        const bool players = static_cast<int>(k) == player;
        if (!vehicle[kVehicleLoaded] || (players ? !vehicle[kVehiclePlayers] : !g_byVehicle))
            continue;
        const LoadedSound* s = choices[k] ? Ready(choices[k]) : nullptr;
        if (choices[k] && !s)
            continue;
        if (Field<u32>(sound, kSoundState) == kSoundPlays) {
            if (WhoseSound(sound, k) != choices[k])
                Restart(cars, k, players, s ? Mix(k, *s, from) : GameRef(from));
        } else if (!players && s) {
            // the game starts these from the vehicle's set, so that's where ours goes for a moment
            own.push_back({&from, from});
            from = Mix(k, *s, from);
        }
    }
    const char r = g_carSounds(cars, nullptr, player);
    for (const auto& [place, from] : own)
        *place = from;
    return r;
}
