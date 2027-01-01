// Turbo, supercharger and blow-off sounds for addon cars, done the same way as the stock cars.
//
// A car's sound set ("<id>_vehiclesound") can point to a "TurboWhine" record. If it doesn't, the car doesn't have any
// of these sounds. The record has:
// - the whine: looped sequences that follow the turbo's speed (revs x throttle, with lag), or the engine's revs on
//   superchargers
// - four blow-off sequences, for letting off with the turbo at 75 % speed or more, 50, 25, and below that
// - two spool-up sequences, for getting on the throttle with the turbo above or below half speed
// - the turbo's lag: how fast it gains and loses speed
// The stock cars share eight of these. We can give a car another car's record, one made from the files in its sound
// folder, or none.
#pragma once

#include <functional>

#include "bundle.hpp"

struct InductionSoundSpec {
    std::string turbo;             // number of a stock car to take the sounds from, or "none". Empty keeps the donor's
    std::string blowOff;           // same thing, but only for the blow-offs
    float turboVolume = 0, blowOffVolume = 0;   // dB
    std::vector<fs::path> files;   // turbo.wav, supercharger.wav, blowoff[_full|_high|_mid|_low][_<n>].wav, spool[_<n>].wav
    bool Empty() const { return turbo.empty() && blowOff.empty() && files.empty() && !turboVolume && !blowOffVolume; }
};

// whether this module knows a sound file by its name
bool IsInductionSoundFile(const fs::path& p);
// whether the car's sound set has a whine or blow-offs
bool HasInductionSound(const Bundle& hi, u32 car);
// Changes the sound set in the HI file. If it can't, you get false and a reason, and it stays the way it was. `stock`
// gets you a stock car's HI file, or null.
bool ApplyInductionSound(const InductionSoundSpec& spec, u32 donor, Bundle& hi, const std::function<const Bundle*(u32 car)>& stock,
                         std::vector<std::string>& notes, std::string* err);
