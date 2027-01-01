// Customize Car in single player while the game is running: bodykits, parts, Autosculpt, tuning and paint (rims,
// tuning and paint for vanilla cars). Fills the pages from custmenu.hpp, swaps the car's files, paint and shape, and
// remembers all of it for every car.
#pragma once

#include "common.hpp"
#include "sculpt.hpp"

struct CustomizeConfig {
    std::set<u32> cars;   // numbers of the cars that have it
    std::set<u32> stock;  // which of those are vanilla
    fs::path looks;       // where your choices get saved
    fs::path log;
    SculptTable sculpt;   // from the conversion
    std::map<u32, u32> partNumbers;   // this too (LoaderResult)
    bool hideDuplicates = true;       // don't park the same car you're driving or just got out of
    bool restorePaint = true;         // put your paint back on after a pursuit
};

void StartCustomize(CustomizeConfig cfg);
