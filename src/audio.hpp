// Reads WAV files, sets levels, and handles the game's two sound codecs and its "Wave" recordings for custom sounds.
#pragma once

#include "common.hpp"

using Samples = std::vector<float>;   // mono, -1..1
constexpr int kRate = 48000;

[[noreturn]] void Bad(const std::string& why);   // throws if the sound can't be used

// EA-XAS v0, the engine sweeps' codec: 32 samples in 19 bytes
Samples XasDecode(const u8* d, size_t size, size_t count);
Bytes XasEncode(const Samples& x);

Samples LoadWav(const fs::path& path);           // takes any PCM or float WAV and gives you 48 kHz mono
Samples Resample(const Samples& x, double from, double to);
double Rms(const float* x, size_t n);
double Rms(const Samples& x);
void SetLevel(Samples& x, double rms);           // rounds off peaks above 0.7 instead of clipping them
Samples Seamless(const Samples& x, size_t fade); // blends the end of a loop into its start

// a "Wave" resource (type 0x81): a 48 kHz recording that plays once or loops without a gap
Bytes MakeWave(const Samples& x, bool loop);
