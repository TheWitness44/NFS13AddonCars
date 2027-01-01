// The game's memory map, which has a fixed budget for every bank and pool. The game reads it once when it starts.
//
// A car's textures and meshes go through the car pool on their way to the graphics card. That's 32 MB, made for stock
// cars of about 7 MB. Addon cars can be up to 29 MB, and if one doesn't fit, it never finishes loading.
#pragma once

#include "common.hpp"

// Raises the Cars bank to these sizes, and the car pool inside it and the Root bank by the same amount (0 = leave it
// alone). Returns a line for the log. Doesn't change anything if the table doesn't look like the one in NFS13.exe
// 1.5.
std::string RaiseCarMemory(u32 graphicsMB, u32 mainMB);

// Same thing for the files that every addon car adds to. That's the game's rules and menu logic (GAMEPLAY.BNDL,
// GAMEMODES.BNDL, the car list and a few more, 3.2 MB with only 64 KB free) and its text (1.1 MB, with 3 KB free in
// the longest language). If a file doesn't fit, the game crashes when you load into the world. rulesResources is how
// many resources those files can have in total (1100, and the game already uses 1083). 0 = leave it alone.
std::string RaiseSharedMemory(u32 rulesMB, u32 textMB, u32 rulesResources);

// For the menu's pages and pictures, which every bodykit, part and paint adds to (3 MB, 2560 resources and 1000
// blocks of picture memory). Free roam already uses about 2100 of the resources.
std::string RaiseMenuMemory(u32 mainMB, u32 resources, u32 pictures);

// For the police radio's lines, which every manufacturer's callouts add to (1.3 MB with 27 KB free, 340 resources
// with 290 in use).
std::string RaiseSpeechMemory(u32 mainMB, u32 resources);

// For the engine sounds (36 MB, 1312 resources). There's one or two extra loaded when your car uses a different car's
// sound.
std::string RaiseCarSoundMemory(u32 mainMB, u32 resources);

// For what the game keeps about each car on the road (a 512 KB heap). Empty if it wasn't found.
std::string RaiseCarBehaviourMemory(u32 addKB);
