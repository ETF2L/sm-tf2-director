// Copyright 2026 ETF2L Contributors, Dave
#include "director/bsp/game_files.h"

#include <filesystem>

namespace director::bsp {

namespace {

// hl2/ next to the game directory, taken lexically: "tf/maps/.." is "tf",
// whose hl2/ is not "tf/maps/hl2", and "." has its hl2/ at "../hl2".
std::string Hl2DirectoryOf(const std::string &gameDirectory) {
	return (std::filesystem::path(gameDirectory) / ".." / "hl2").lexically_normal().string();
}

// Whether a path names a file below the game's directories: relative, with
// no ".." component and no NUL, as the engine's file system takes a game
// path. A map's static prop names come from the map itself.
bool IsGamePath(const std::string &path) {
	if (path.empty() || path.front() == '/' || path.front() == '\\' || path.find('\0') != std::string::npos) {
		return false;
	}
	size_t start = 0;
	while (start <= path.size()) {
		size_t end = path.find_first_of("/\\", start);
		if (end == std::string::npos) end = path.size();
		if (path.compare(start, end - start, "..") == 0) {
			return false;
		}
		start = end + 1;
	}
	return true;
}

std::string Join(const std::string &directory, const std::string &path) {
	if (directory.empty() || directory.back() == '/' || directory.back() == '\\') {
		return directory + path;
	}
	return directory + "/" + path;
}

}  // namespace

GameFiles::GameFiles(const std::string &gameDirectory, std::unique_ptr<PakFile> pakFile)
    : pakFile_(std::move(pakFile)) {
	std::string hl2Directory = Hl2DirectoryOf(gameDirectory);
	for (const std::string &archivePath :
	     {Join(gameDirectory, "tf2_misc_dir.vpk"), Join(hl2Directory, "hl2_misc_dir.vpk")}) {
		Result<VpkArchive> archive = VpkArchive::Open(archivePath);
		if (archive) {
			archives_.push_back(std::move(archive.value));
		}
	}
	looseDirectories_ = {gameDirectory, hl2Directory, Join(gameDirectory, "download")};
}

std::optional<std::vector<uint8_t>> GameFiles::Read(const std::string &path) const {
	if (!IsGamePath(path)) {
		return std::nullopt;
	}
	if (pakFile_) {
		if (std::optional<std::vector<uint8_t>> bytes = pakFile_->Read(path)) {
			return bytes;
		}
	}
	for (const auto &archive : archives_) {
		if (std::optional<std::vector<uint8_t>> bytes = archive->Read(path)) {
			return bytes;
		}
	}
	for (const std::string &directory : looseDirectories_) {
		if (std::optional<std::vector<uint8_t>> bytes = ReadFileBytes(Join(directory, path))) {
			return bytes;
		}
	}
	return std::nullopt;
}

}  // namespace director::bsp
