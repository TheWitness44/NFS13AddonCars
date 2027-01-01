// Everything you can pick for a car in Customize Car, and the short text that other players in a lobby get it as. Two
// PCs with the same car have the same numbers for its kits, parts and paints, because those are made from their names.
#pragma once

#include "tuning.hpp"

#include <array>

struct Look {
    u32 kit = 0, paint = 0, parts[kPartKindCount] = {};   // pack ids, 0 = nothing picked
};

template <size_t N> constexpr std::array<u32, N> StockOf(const TuneSlider (&sliders)[N])
{
    std::array<u32, N> out = {};
    for (size_t k = 0; k < N; ++k)
        out[k] = sliders[k].stock;
    return out;
}
struct Tuning {   // in percent
    std::array<u32, kStanceCount> stance = StockOf(kStanceSet);
    std::array<u32, kNoteCount> note = StockOf(kNoteSet);
    u32 sound = 0;   // whose engine sound it uses. 0: stock
};

struct CarBuild {
    u32 car = 0;
    Look look;
    Tuning tuning;
    std::map<u32, u32> pulled;   // how far its Autosculpt zones are pulled, in percent, by pack id
};

// Only has what isn't stock, so it's short. It's letters, digits, - and _.
std::string BuildText(const CarBuild& b);
// False if the text is cut off or broken. It comes from other people's games, so the numbers in it might not exist here.
bool ReadBuild(const std::string& text, CarBuild& b);
