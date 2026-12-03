// Copyright 2026 ETF2L Contributors, Dave
//
// Valve's LZMA lumps: most TF2 maps store their lumps compressed, each with a
// 17 byte header ("LZMA", the decompressed size, the compressed size, the five
// LZMA property bytes) in front of a raw LZMA1 stream. The decoder follows the
// reference decoder of the LZMA SDK (LzmaSpec.cpp, public domain).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace director::bsp {

// Whether the bytes start with Valve's LZMA header.
bool IsValveLzma(const uint8_t *data, size_t size);

// Decompresses one lump of at most maxSize decompressed bytes; a header that
// claims more is refused before anything is allocated. Returns an empty
// string on success, else what is wrong with the data; `output` holds the
// decompressed bytes on success.
std::string DecompressValveLzma(const uint8_t *data, size_t size, size_t maxSize, std::vector<uint8_t> &output);

}  // namespace director::bsp
