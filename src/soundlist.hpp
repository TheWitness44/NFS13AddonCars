// What you can pick in ENGINE SOUND besides stock: the engines of the game's cars, the ones of other addon cars, and
// the folders in addons\_sounds.
#pragma once

#include "common.hpp"

struct GameSound {
    u32 car;
    const char* name;
};
// one car for every engine in the game
std::vector<GameSound> GameSounds(const fs::path& game);

// addons\_sounds\<name>\ has the same files as a car's sound folder, a picture for the menu, and a sound.ini with the
// keys from [Sound] in addon.ini
struct SoundFolder {
    std::string name;
    std::vector<fs::path> engine, whine;
    fs::path ini, picture;
};
std::vector<SoundFolder> SoundFolders(const fs::path& addons);
