// Command line tools for people making addon cars. One gives you a folder to start from and the other checks a
// finished car.
#pragma once

#include "common.hpp"

// lists the game's cars and the numbers their files use
bool ListCars(const fs::path& game);

// Makes addons\<name> with an addon.ini and the car files. from is either the number of one of the game's cars, or a
// car file (it grabs the LO file too). Never overwrites anything.
bool NewCar(const fs::path& game, const fs::path& addons, const std::string& name, const fs::path& from);

// Converts a copy of the car's folder the same way launching the game would, and says what's wrong with it. The
// folder itself doesn't change.
bool CheckCar(const fs::path& game, const fs::path& folder);
