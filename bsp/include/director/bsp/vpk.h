// Copyright 2026 ETF2L Contributors, Dave
//
// Valve's VPK archives, versions 1 and 2: a directory file `<name>_dir.vpk`
// with a tree of extension, path and file name, and the data in the archives
// `<name>_NNN.vpk` next to it (or behind the tree, archive index 0x7fff).
// Each file may keep its first bytes in the directory itself (preload).
// Layout as the Valve Developer Community's VPK page describes it.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "director/bsp/bsp_file.h"

namespace director::bsp {

class VpkArchive {
public:
	// Reads the directory file's tree; the archives are opened per read.
	static Result<VpkArchive> Open(const std::string &directoryPath);

	// Paths as NormalizeGamePath gives them, e.g. "models/props_farm/wood_pile.mdl".
	bool Contains(const std::string &path) const { return entries_.count(path) != 0; }
	// The file's bytes, or nothing when it is not in the archive or its
	// archive cannot be read.
	std::optional<std::vector<uint8_t>> Read(const std::string &path) const;
	size_t FileCount() const { return entries_.size(); }

private:
	struct Entry {
		uint16_t archive = 0;
		uint32_t offset = 0;
		uint32_t length = 0;
		size_t preloadOffset = 0;  // into preload_
		uint16_t preloadLength = 0;
	};

	VpkArchive() = default;
	std::string ArchivePath(uint16_t archive) const;

	std::string directoryPath_;
	size_t dataOffset_ = 0;  // where archive 0x7fff's data starts in the directory file
	std::vector<uint8_t> preload_;
	std::unordered_map<std::string, Entry> entries_;
};

}  // namespace director::bsp
