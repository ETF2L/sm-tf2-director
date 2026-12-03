// Copyright 2026 ETF2L Contributors, Dave
#include "director/bsp/pak_file.h"

#include <cstring>

#include "byte_range.h"
#include "director/bsp/lzma.h"
#include "director/bsp/static_props.h"

namespace director::bsp {

namespace {

constexpr uint32_t kEndOfDirectorySignature = 0x06054b50;
constexpr uint32_t kDirectoryEntrySignature = 0x02014b50;
constexpr uint32_t kLocalHeaderSignature = 0x04034b50;
constexpr size_t kEndOfDirectorySize = 22;
constexpr size_t kDirectoryEntrySize = 46;
constexpr size_t kLocalHeaderSize = 30;
constexpr size_t kMaxCommentSize = 0xffff;
constexpr int kMethodStored = 0;
constexpr int kMethodLzma = 14;
// A zip LZMA entry starts with the LZMA SDK version (2 bytes), the size of
// the properties (2 bytes) and the five property bytes.
constexpr size_t kZipLzmaHeaderSize = 9;
constexpr size_t kValveLzmaHeaderSize = 17;
// The most bytes one entry may decompress to: far beyond any model file.
constexpr size_t kMaxEntrySize = size_t{256} << 20;

uint32_t ReadU32(const uint8_t *data) {
	return uint32_t{data[0]} | (uint32_t{data[1]} << 8) | (uint32_t{data[2]} << 16) | (uint32_t{data[3]} << 24);
}

uint16_t ReadU16(const uint8_t *data) { return static_cast<uint16_t>(data[0] | (data[1] << 8)); }

void WriteU32(uint8_t *data, uint32_t value) {
	for (int i = 0; i < 4; i++) {
		data[i] = uint8_t(value >> (8 * i));
	}
}

// The end of central directory record, searched backwards over the comment.
std::optional<size_t> FindEndOfDirectory(const std::vector<uint8_t> &bytes) {
	if (bytes.size() < kEndOfDirectorySize) {
		return std::nullopt;
	}
	size_t last = bytes.size() - kEndOfDirectorySize;
	size_t first = last > kMaxCommentSize ? last - kMaxCommentSize : 0;
	for (size_t at = last + 1; at-- > first;) {
		if (ReadU32(bytes.data() + at) == kEndOfDirectorySignature) {
			return at;
		}
	}
	return std::nullopt;
}

// A zip LZMA entry decoded with Valve's LZMA decoder, behind a Valve header
// made from the entry's sizes and properties.
std::optional<std::vector<uint8_t>> DecompressZipLzma(const uint8_t *data, size_t compressedSize, size_t size) {
	if (compressedSize < kZipLzmaHeaderSize || ReadU16(data + 2) != 5) {
		return std::nullopt;
	}
	size_t streamSize = compressedSize - kZipLzmaHeaderSize;
	std::vector<uint8_t> valve(kValveLzmaHeaderSize + streamSize);
	std::memcpy(valve.data(), "LZMA", 4);
	WriteU32(valve.data() + 4, uint32_t(size));
	WriteU32(valve.data() + 8, uint32_t(streamSize));
	std::memcpy(valve.data() + 12, data + 4, 5);
	std::memcpy(valve.data() + kValveLzmaHeaderSize, data + kZipLzmaHeaderSize, streamSize);
	std::vector<uint8_t> output;
	if (!DecompressValveLzma(valve.data(), valve.size(), size, output).empty() || output.size() != size) {
		return std::nullopt;
	}
	return output;
}

}  // namespace

Result<PakFile> PakFile::Parse(std::vector<uint8_t> bytes) {
	std::unique_ptr<PakFile> pak(new PakFile());
	if (bytes.empty()) {
		return {std::move(pak), ""};
	}
	std::optional<size_t> end = FindEndOfDirectory(bytes);
	if (!end) {
		return {nullptr, "the pakfile has no zip directory"};
	}
	size_t entryCount = ReadU16(bytes.data() + *end + 10);
	size_t position = ReadU32(bytes.data() + *end + 16);
	for (size_t i = 0; i < entryCount; i++) {
		if (!detail::FitsIn(position, kDirectoryEntrySize, bytes.size()) ||
		    ReadU32(bytes.data() + position) != kDirectoryEntrySignature) {
			return {nullptr, "pakfile entry " + std::to_string(i) + " is broken"};
		}
		const uint8_t *entry = bytes.data() + position;
		size_t nameLength = ReadU16(entry + 28);
		size_t entryLength = kDirectoryEntrySize + nameLength + ReadU16(entry + 30) + ReadU16(entry + 32);
		size_t localOffset = ReadU32(entry + 42);
		if (!detail::FitsIn(position, entryLength, bytes.size()) ||
		    !detail::FitsIn(localOffset, kLocalHeaderSize, bytes.size()) ||
		    ReadU32(bytes.data() + localOffset) != kLocalHeaderSignature) {
			return {nullptr, "pakfile entry " + std::to_string(i) + " is broken"};
		}
		std::string name(reinterpret_cast<const char *>(entry + kDirectoryEntrySize), nameLength);
		const uint8_t *local = bytes.data() + localOffset;
		Entry record;
		record.method = ReadU16(entry + 10);
		record.compressedSize = ReadU32(entry + 20);
		record.size = ReadU32(entry + 24);
		record.dataOffset = uint64_t(localOffset) + kLocalHeaderSize + ReadU16(local + 26) + ReadU16(local + 28);
		position += entryLength;
		if (!detail::FitsIn(record.dataOffset, record.compressedSize, bytes.size())) {
			return {nullptr, "pakfile entry " + name + " runs past the lump"};
		}
		if (record.size > kMaxEntrySize) {
			return {nullptr, "pakfile entry " + name + " claims " + std::to_string(record.size) +
			                     " bytes, more than the " + std::to_string(kMaxEntrySize) + " an entry may hold"};
		}
		if (record.method != kMethodStored && record.method != kMethodLzma) {
			pak->unreadableCount_++;
			continue;
		}
		pak->entries_.emplace(NormalizeGamePath(name), record);
	}
	pak->bytes_ = std::move(bytes);
	return {std::move(pak), ""};
}

std::optional<std::vector<uint8_t>> PakFile::Read(const std::string &path) const {
	auto found = entries_.find(path);
	if (found == entries_.end()) {
		return std::nullopt;
	}
	const Entry &entry = found->second;
	const uint8_t *data = bytes_.data() + size_t(entry.dataOffset);
	if (entry.method == kMethodLzma) {
		return DecompressZipLzma(data, size_t(entry.compressedSize), size_t(entry.size));
	}
	return std::vector<uint8_t>(data, data + size_t(entry.compressedSize));
}

}  // namespace director::bsp
