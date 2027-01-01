// Gives the game our files instead of the original ones without needing NFS13Fix, by hooking CreateFileW and
// CreateFileA in KernelBase through their hot-patch points.
#pragma once

#include "common.hpp"

// game-relative path (like VEHICLES\VEHICLELIST.BNDL) -> the file to open instead
bool InstallRedirects(const fs::path& game, const std::vector<std::pair<std::string, fs::path>>& files);
