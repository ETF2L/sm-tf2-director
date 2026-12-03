// Copyright 2026 ETF2L Contributors, Dave
//
// A minimal PNG encoder without compression (zlib stored blocks, filter 0),
// and base64 for data URLs.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace lab {

// An 8 bit gray and alpha image (PNG color type 4): two bytes per pixel,
// rows top to bottom. Throws LabError when pixels does not fit the size.
std::string EncodeGrayAlphaPng(int width, int height, const std::vector<uint8_t> &pixels);

// CRC-32 of PNG and zlib's Adler-32, exposed for tests.
uint32_t Crc32(const uint8_t *data, size_t length, uint32_t crc = 0);
uint32_t Adler32(const uint8_t *data, size_t length);

std::string Base64(const std::string &bytes);

}  // namespace lab
