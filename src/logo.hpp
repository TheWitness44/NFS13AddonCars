// Manufacturer logos. Fits a picture into the game's 256x128 DXT5 (BC3) logo texture. It's integer math only, so
// manufacturers.py gives the same bytes.
#pragma once

#include "common.hpp"

constexpr int kLogoW = 256, kLogoH = 128;

constexpr int kThumbW = 64, kThumbH = 32;   // the menu's paint and livery pictures

// Fits a picture (PNG, JPG, TGA or BMP) into w x h RGBA with transparent black around it. False if it can't be read.
bool LogoRgba(const fs::path& path, Bytes& rgba, std::string* err, int w = kLogoW, int h = kLogoH);
// 256x128 RGBA -> DXT5 blocks (32768 bytes)
Bytes Bc3(const Bytes& rgba, int w = kLogoW, int h = kLogoH);
