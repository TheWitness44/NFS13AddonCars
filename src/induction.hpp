// What a car comes with (naturally aspirated, turbo, supercharger, or nothing to boost), for the FORCED INDUCTION
// class in NFS13 Car Performance Mods. We write it to <addons folder>\_cache\induction.ini, and Performance Mods
// reads it from there. It's from ForcedInduction in addon.ini, or else the original car's.
#pragma once

#include "common.hpp"

enum class Induction { Natural, Turbo, Supercharger, None };   // None: nothing to boost (electric)

// looks up one of the game's cars in a built-in list. Any other car is Natural
Induction StockInduction(u32 vehicleId);
// "turbo", "supercharger", "natural" (or "na") or "none". False for anything else
bool ParseInduction(const std::string& text, Induction& out);
const char* InductionName(Induction i);
