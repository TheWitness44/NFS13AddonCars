// Reads and writes an addon car's stats.ini (same format car_stats.py exports). That covers the menu numbers in its
// car list entry, plus the handling record and rigid body in its HI and LO files.
#pragma once

#include "bundle.hpp"

bool ApplyStatsIni(const Ini& ini, u32 vehicleId, Bundle& hi, Bundle& lo, Bytes& entry,
                   std::vector<std::string>& changes, std::string* err);
// the car's idle and rev limiter before it gets renumbered. If stats.ini has them, those win
bool EngineRevs(const Bundle& hi, u32 vehicleId, const fs::path& statsIni, float* idle, float* limiter);
// the car's stats as stats.ini text (CRLF), exactly what car_stats.py export writes
bool ExportStatsIni(u32 vehicleId, const Bundle& hi, const Bytes& entry, std::string& text, std::string* err);
