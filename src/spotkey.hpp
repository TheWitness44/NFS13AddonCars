// Lets you place jack spots in the game. Stop the car where you want one and press the key. It gets written to the
// addon.ini of the car you're driving, and it's there the next time you launch the game.
#pragma once

#include "common.hpp"

struct SpotKeyConfig {
    int key = 122;                        // a Windows key code (122 = F11), 0 = off
    std::map<u32, fs::path> cars;         // addon car number -> its addon.ini (which might not exist yet)
    fs::path elsewhere;                   // where the spot goes if you're not in an addon car
    fs::path log;
};

void StartSpotKey(const SpotKeyConfig& cfg);

// adds a [Spot n] section to an addon.ini, using the first free number. Returns n, or 0 if it couldn't write it
int AppendSpot(const fs::path& ini, const float pos[3], float heading, float pitch);
