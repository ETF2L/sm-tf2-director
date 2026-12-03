// Copyright 2026 ETF2L Contributors, Dave
//
// The files a TF2 game server finds for a map, in the order of tf's
// gameinfo.txt search paths without tf/custom: the map's pakfile first, then
// tf/tf2_misc.vpk, hl2/hl2_misc.vpk, loose files under tf/ and hl2/, and
// last tf/download/.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "director/bsp/pak_file.h"
#include "director/bsp/vpk.h"

namespace director::bsp {

class GameFiles {
public:
	// `gameDirectory` is the tf directory of a TF2 installation, hl2 the
	// directory next to it, taken lexically ("tf/maps/.." is "tf"); archives
	// and directories that are not there are left out.
	GameFiles(const std::string &gameDirectory, std::unique_ptr<PakFile> pakFile);

	// A path as NormalizeGamePath gives it; nothing for a path that could
	// leave the game's directories (absolute, a ".." component, a NUL).
	std::optional<std::vector<uint8_t>> Read(const std::string &path) const;
	// How many of the two VPK archives opened.
	int ArchiveCount() const { return int(archives_.size()); }
	const PakFile *GetPakFile() const { return pakFile_.get(); }

private:
	std::unique_ptr<PakFile> pakFile_;
	std::vector<std::unique_ptr<VpkArchive>> archives_;
	std::vector<std::string> looseDirectories_;  // tf, hl2 and tf/download, in search order
};

}  // namespace director::bsp
