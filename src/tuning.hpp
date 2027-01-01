// The TUNING pages in Customize Car, which every car has. This has the sliders for STANCE and EXHAUST NOTE, and
// everything that the parts of the plugin behind them share.
#pragma once

#include "bundle.hpp"
#include "paintpacks.hpp"

struct TuneSlider {
    const char* name;
    u32 stock;   // percent where the car is stock
};
constexpr TuneSlider kStanceSet[] = {
    {"RIDE HEIGHT", 50},       {"FRONT CAMBER", 0},      {"REAR CAMBER", 0},     {"FRONT TRACK WIDTH", 50},
    {"REAR TRACK WIDTH", 50},  {"FRONT WHEEL SIZE", 50}, {"REAR WHEEL SIZE", 50},
};
constexpr TuneSlider kNoteSet[] = {{"TONE", 50}, {"POPS", 50}, {"TURBO", 50}, {"VOLUME", 50}};
constexpr size_t kStanceCount = std::size(kStanceSet), kNoteCount = std::size(kNoteSet);

// Their menu groups (PaintGroup), above all the others. There's a pack for each slider, then the row that resets them
// and the one that closes the page.
constexpr u32 kStanceMenu = 0xFF000001, kNoteMenu = 0xFF000002;
constexpr u32 kSoundMenu = 0xFF000003;   // and the one for ENGINE SOUND: stock first, then the others. A pack's livery
                                         // is the number of the car the sound is from (soundswap.hpp), 0 for the first
                                         // one

// A car file says which car it's for and how big its tires are, in 8 bytes of its graphics spec that are 0 in every
// file from the game. First the car's number (kits and liveries have it too), then the front tire and the rear tire.
constexpr size_t kSpecCar = 0x28, kSpecTyres = 0x2C;

struct GameRef {   // a place in one of the running game's resources
    u8* res = nullptr;
    u32 off = 0;
    bool operator==(const GameRef& r) const { return res == r.res && off == r.off; }
};
constexpr size_t kResData = 40;   // where a resource has the address of its data

// the graphics spec that a reference in the running game points to, null if there isn't one
inline const u8* SpecAt(const u8* ref)
{
    const u8* res = *reinterpret_cast<const u8* const*>(ref);
    const u8* data = res ? *reinterpret_cast<const u8* const*>(res + kResData) : nullptr;
    return data ? data + *reinterpret_cast<const u32*>(ref + 4) : nullptr;
}

// a setting for each car. The menu writes it, and the game's drawing and sound threads read it
template <class T> class ByCar {
public:
    void Set(u32 car, const T& value)
    {
        u32 k = 0;
        while (k < count_ && cars_[k] != car)
            ++k;
        if (k == kMost)
            return;   // there can't be this many
        values_[k] = value;
        cars_[k] = car;
        if (k == count_)
            count_ = k + 1;
    }
    const T* Find(u32 car) const
    {
        for (u32 k = 0; car && k < count_; ++k)
            if (cars_[k] == car)
                return &values_[k];
        return nullptr;
    }

private:
    static constexpr u32 kMost = kPartSlots + kMostStock;
    T values_[kMost];
    u32 cars_[kMost] = {};
    volatile u32 count_ = 0;
};
