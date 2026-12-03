// Copyright 2026 ETF2L Contributors, Dave
//
// The pakfile lump: a zip archive of the files a map packs (custom models,
// materials). Its entries are stored or, as bspzip compresses them, LZMA
// compressed (zip method 14), both read; entries of other methods (deflate)
// are counted and left out. Layout as PKWARE's APPNOTE.TXT describes it.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "director/bsp/bsp_file.h"

namespace director::bsp {

class PakFile {
public:
	// Reads the central directory of the zip bytes; an empty lump is an
	// empty archive.
	static Result<PakFile> Parse(std::vector<uint8_t> bytes);

	// Paths as NormalizeGamePath gives them.
	bool Contains(const std::string &path) const { return entries_.count(path) != 0; }
	// The entry's bytes, or nothing when it is missing or broken.
	std::optional<std::vector<uint8_t>> Read(const std::string &path) const;
	size_t FileCount() const { return entries_.size(); }
	// Entries left out for their compression method.
	size_t UnreadableCount() const { return unreadableCount_; }

private:
	// Offsets and sizes in uint64_t, so their sums cannot wrap; Parse has
	// checked that each entry's data lies within the bytes.
	struct Entry {
		int method = 0;
		uint64_t dataOffset = 0;
		uint64_t compressedSize = 0;
		uint64_t size = 0;
	};

	PakFile() = default;

	std::vector<uint8_t> bytes_;
	std::unordered_map<std::string, Entry> entries_;
	size_t unreadableCount_ = 0;
};

}  // namespace director::bsp
