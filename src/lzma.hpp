// Unpacks LZMA, which some programs use inside a .zip and miniz can't read.
#pragma once

#include "common.hpp"

// data is a .zip entry with method 14 as it's stored, and size is how big it is unpacked. False if it's damaged.
bool UnpackZipLzma(const Bytes& data, size_t size, Bytes& out);
