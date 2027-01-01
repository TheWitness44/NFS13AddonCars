// Custom engine sounds for addon cars, in the format the game uses.
//
// Every stock engine is two families (engine and exhaust) with three "Ginsu" sweeps each (full, part and off
// throttle). A sweep is one recording through the rev range, cut into engine cycles, and the game plays it cycle by
// cycle at whatever revs the car is at. Each family also has a looped idle, and other racers use one short sweep per
// family. This makes all ten of them from the files in a car's sound folder and replaces the original car's.
#pragma once

#include "bundle.hpp"

struct EngineSoundSpec {
    std::vector<fs::path> files;   // [engine_|exhaust_]<full|part|off>[_<rpm>|_<rpm>-<rpm>].wav/.gin, ..._idle.wav
    float volume = 0;              // dB, on top of the original car's levels
    float idleRpm = 1000, limiterRpm = 7000;   // the car's idle and limiter, which are the two ends of its sound
};

// whether this module knows a sound file by its name (there can be other files in the folder)
bool IsEngineSoundFile(const fs::path& p);
// Replaces the sounds in both car files. If it can't, you get false and a reason, and they stay the way they were.
bool ApplyEngineSound(const EngineSoundSpec& spec, Bundle& hi, Bundle& lo, std::vector<std::string>& notes, std::string* err);
