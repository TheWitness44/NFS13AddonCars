// Sorts whatever you drop into the addons folder, so every car ends up in a separate folder.
#pragma once

#include "common.hpp"

// the car files that replace one stock car
struct CarFiles {
    u32 donor = 0;
    fs::path hi, lo;
    bool stockLo = false;   // it doesn't have an LO file, so lo is the original car's
    size_t versions = 1;    // how many HI files there were to pick from
};

using Problems = std::map<std::string, std::string>;   // a folder or file in addons -> why it didn't turn into a car

using CarPaths = std::map<u32, std::vector<fs::path>>;   // stock car number -> HI (or LO) files made for it

// VEH_<digits><suffix> -> digits, or 0; suffix is "_HI.BNDL" or "_LO.BNDL"
u32 DonorOf(const fs::path& p, const char* suffix);
// why a car file can't be used. Empty if it's a PC bundle for Most Wanted (2012)
std::string BundleProblem(const fs::path& p);
// a file name for the log, in any language
std::string NameOf(const fs::path& p);

// The cars you get out of a folder's files, with the one to use first. Some mods include copies of the vanilla files
// so you can undo them, and those only count if there's nothing else.
std::vector<CarFiles> PickCars(CarPaths his, const CarPaths& los, const fs::path& game);

// Unpacks .zip downloads (and moves them to _unpacked), and makes a folder for cars that don't have one or are
// sharing one. Never replaces anything.
void TidyAddons(const fs::path& addons, const fs::path& game, Problems& problems);
