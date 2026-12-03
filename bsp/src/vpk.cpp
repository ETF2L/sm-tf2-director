// Copyright 2026 ETF2L Contributors, Dave
#include "director/bsp/vpk.h"

#include <cstdio>
#include <cstring>
#include <fstream>

#include "byte_range.h"
#include "director/bsp/static_props.h"

namespace director::bsp {

namespace {

constexpr uint32_t kSignature = 0x55aa1234;
constexpr size_t kHeaderV1Size = 12;
constexpr size_t kHeaderV2Size = 28;
constexpr size_t kEntrySize = 18;  // CRC, preload size, archive, offset, length, terminator
constexpr uint16_t kTerminator = 0xffff;
constexpr uint16_t kInDirectory = 0x7fff;

uint32_t ReadU32(const uint8_t *data) {
	return uint32_t{data[0]} | (uint32_t{data[1]} << 8) | (uint32_t{data[2]} << 16) | (uint32_t{data[3]} << 24);
}

uint16_t ReadU16(const uint8_t *data) { return static_cast<uint16_t>(data[0] | (data[1] << 8)); }

// The range of the file, or nothing when the file is shorter.
std::optional<std::vector<uint8_t>> ReadFileRange(const std::string &path, uint64_t offset, size_t length) {
	std::ifstream file(path, std::ios::binary | std::ios::ate);
	if (!file) {
		return std::nullopt;
	}
	std::streamoff fileSize = file.tellg();
	if (fileSize < 0 || !detail::FitsIn(offset, length, uint64_t(fileSize))) {
		return std::nullopt;
	}
	std::vector<uint8_t> bytes(length);
	file.seekg(std::streamoff(offset));
	if (!file.read(reinterpret_cast<char *>(bytes.data()), std::streamsize(length))) {
		return std::nullopt;
	}
	return bytes;
}

// The tree's null terminated strings, each checked against the tree's end.
class TreeReader {
public:
	TreeReader(const uint8_t *data, size_t size) : data_(data), size_(size) {}

	bool Next(std::string &text) {
		const void *end = std::memchr(data_ + position_, '\0', size_ - position_);
		if (!end) {
			return false;
		}
		size_t length = size_t(static_cast<const uint8_t *>(end) - (data_ + position_));
		text.assign(reinterpret_cast<const char *>(data_ + position_), length);
		position_ += length + 1;
		return true;
	}
	const uint8_t *Take(size_t count) {
		if (count > size_ - position_) {
			return nullptr;
		}
		const uint8_t *data = data_ + position_;
		position_ += count;
		return data;
	}

private:
	const uint8_t *data_;
	size_t size_;
	size_t position_ = 0;
};

}  // namespace

Result<VpkArchive> VpkArchive::Open(const std::string &directoryPath) {
	static constexpr const char kDirSuffix[] = "_dir.vpk";
	size_t suffixLength = sizeof(kDirSuffix) - 1;
	if (directoryPath.size() < suffixLength ||
	    directoryPath.compare(directoryPath.size() - suffixLength, suffixLength, kDirSuffix) != 0) {
		return {nullptr, directoryPath + ": a VPK directory file's name ends in _dir.vpk"};
	}
	std::optional<std::vector<uint8_t>> file = ReadFileBytes(directoryPath);
	if (!file) {
		return {nullptr, "cannot read " + directoryPath};
	}
	const std::vector<uint8_t> &bytes = *file;
	if (bytes.size() < kHeaderV1Size || ReadU32(bytes.data()) != kSignature) {
		return {nullptr, directoryPath + ": not a VPK directory file"};
	}
	uint32_t version = ReadU32(bytes.data() + 4);
	if (version != 1 && version != 2) {
		return {nullptr, directoryPath + ": VPK version " + std::to_string(version) + ", only 1 and 2 are read"};
	}
	size_t headerSize = version == 1 ? kHeaderV1Size : kHeaderV2Size;
	size_t treeSize = ReadU32(bytes.data() + 8);
	if (!detail::FitsIn(headerSize, treeSize, bytes.size())) {
		return {nullptr, directoryPath + ": the tree runs past the file"};
	}

	std::unique_ptr<VpkArchive> archive(new VpkArchive());
	archive->directoryPath_ = directoryPath;
	archive->dataOffset_ = headerSize + treeSize;
	TreeReader tree(bytes.data() + headerSize, treeSize);
	std::string extension, directory, name;
	auto broken = [&]() -> Result<VpkArchive> { return {nullptr, directoryPath + ": broken directory tree"}; };
	for (;;) {
		if (!tree.Next(extension)) return broken();
		if (extension.empty()) break;
		for (;;) {
			if (!tree.Next(directory)) return broken();
			if (directory.empty()) break;
			for (;;) {
				if (!tree.Next(name)) return broken();
				if (name.empty()) break;
				const uint8_t *entry = tree.Take(kEntrySize);
				if (!entry || ReadU16(entry + 16) != kTerminator) return broken();
				Entry record;
				record.preloadLength = ReadU16(entry + 4);
				record.archive = ReadU16(entry + 6);
				record.offset = ReadU32(entry + 8);
				record.length = ReadU32(entry + 12);
				const uint8_t *preload = tree.Take(record.preloadLength);
				if (!preload) return broken();
				record.preloadOffset = archive->preload_.size();
				archive->preload_.insert(archive->preload_.end(), preload, preload + record.preloadLength);
				std::string path = directory == " " ? name : directory + "/" + name;
				if (extension != " ") {
					path += "." + extension;
				}
				archive->entries_.emplace(NormalizeGamePath(path), record);
			}
		}
	}
	return {std::move(archive), ""};
}

std::string VpkArchive::ArchivePath(uint16_t archive) const {
	static constexpr const char kDirSuffix[] = "_dir.vpk";
	std::string base = directoryPath_.substr(0, directoryPath_.size() - (sizeof(kDirSuffix) - 1));
	char number[16];
	std::snprintf(number, sizeof(number), "_%03u.vpk", unsigned(archive));
	return base + number;
}

std::optional<std::vector<uint8_t>> VpkArchive::Read(const std::string &path) const {
	auto found = entries_.find(path);
	if (found == entries_.end()) {
		return std::nullopt;
	}
	const Entry &entry = found->second;
	std::vector<uint8_t> bytes(preload_.begin() + std::ptrdiff_t(entry.preloadOffset),
	                           preload_.begin() + std::ptrdiff_t(entry.preloadOffset + entry.preloadLength));
	if (entry.length == 0) {
		return bytes;
	}
	bool isInDirectory = entry.archive == kInDirectory;
	std::string archivePath = isInDirectory ? directoryPath_ : ArchivePath(entry.archive);
	uint64_t offset = isInDirectory ? uint64_t(dataOffset_) + entry.offset : uint64_t(entry.offset);
	std::optional<std::vector<uint8_t>> data = ReadFileRange(archivePath, offset, entry.length);
	if (!data) {
		return std::nullopt;
	}
	bytes.insert(bytes.end(), data->begin(), data->end());
	return bytes;
}

}  // namespace director::bsp
