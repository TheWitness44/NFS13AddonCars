// Finds the replacer cars you dropped into the addons folder and turns them into addon cars.
#pragma once

#include <functional>

#include "common.hpp"
#include "dropin.hpp"
#include "sculpt.hpp"
#include "spotlist.hpp"

struct LoaderOptions {
    fs::path game;             // the game folder
    fs::path addons;           // where people drop their cars
    fs::path outRoot;          // where the generated files go
    bool mergeWithMods = true; // outRoot is the mods folder, so files that other mods put there get built on
    fs::path langBase;         // optional: start from these language tables instead of the game's
    bool force = false;        // convert again even if nothing changed
    bool gameRims = true;      // lets every car use rims from some of the game's cars
    bool stockCars = false;    // vanilla cars get rims and tuning too
    bool gameSounds = true;    // and their engine sounds
    int spots = kMostSpots;    // how many jack spots the game has room for (GrowSpotList)
    std::function<void(const std::string&)> progress;   // gets told what's happening while cars convert
};

struct LoaderResult {
    bool ok = false;
    bool rebuilt = false;
    int cars = 0;
    std::set<u32> stock;                                   // the vanilla cars that got them
    std::map<u32, fs::path> inis;                          // addon car number -> its addon.ini, which might not exist
    Problems problems;                                     // things you dropped in that didn't turn into a car
    std::vector<std::pair<std::string, fs::path>> files;   // game-relative path -> generated file
    SculptTable sculpt;                                    // the cars' Autosculpt zones and shapes
    std::map<u32, u32> partNumbers;                        // the numbers of the cars' part groups (PartNumber), by their ids
};

LoaderResult RunAddons(const LoaderOptions& opt);

// things in an addon.ini that we don't know: "[section]" or "[section] key"
std::vector<std::string> UnknownKeys(const fs::path& addonIni);

extern const char* kAddonCarsVersion;
