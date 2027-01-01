// Makes room in the game's code for new jack spots, and for cars with more stuff on them.
//
// The list of live jack spots has a fixed length, and the game fills it without checking: 184 spots and an end mark,
// and it uses 183 of them. The list is inside the car swap behaviour's object, so to make it longer we move
// everything after it.
#pragma once

#include "common.hpp"

constexpr int kStockSpots = 184;    // how many spots the game's list has room for, without its end mark
constexpr int kMostSpots = 239;     // with the longer list. It's the same as NFS13Unlimiter's, so it doesn't matter
                                    // which one goes first

// Makes the list longer and returns how many spots fit now. Call it before the game makes the object. If it's a
// different version of NFS13.exe, it doesn't change anything.
int GrowSpotList();

// where the number of spots is in the car swap behaviour's object
u32 SpotCountOffset();

// Makes more room for the places on a car that the game looks up (wheels, lights, exhausts and so on), 3 KB for every
// car. Stock cars use up to 2.8 KB, and a car that needs more than it has crashes the game. Needs
// RaiseCarBehaviourMemory. False if the code isn't what we expect.
bool GrowCarLocators();
