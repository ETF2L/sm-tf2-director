// Copyright 2026 ETF2L Contributors, Dave
//
// Layouts: StaticPropDictLump_t and StaticPropLump*_t of public/gamebspfile.h.
#include "director/bsp/static_props.h"

#include <cctype>
#include <cstring>

#include "byte_range.h"

namespace director::bsp {

namespace {

constexpr size_t kNameLength = 128;  // STATIC_PROP_NAME_LENGTH
constexpr size_t kMinRecordSize = 32;  // origin, angles, type, leaves, solid and the v4 flags byte
constexpr int kMinVersion = 4;

int32_t ReadI32(const uint8_t *data) {
	int32_t value;
	std::memcpy(&value, data, 4);
	return value;
}

float ReadF32(const uint8_t *data) {
	float value;
	std::memcpy(&value, data, 4);
	return value;
}

Vec3 ReadVec3(const uint8_t *data) { return {ReadF32(data), ReadF32(data + 4), ReadF32(data + 8)}; }

// Reads the lump front to back; every read is checked against its end.
class LumpReader {
public:
	explicit LumpReader(const std::vector<uint8_t> &bytes) : bytes_(bytes) {}

	bool Has(uint64_t count) const { return detail::FitsIn(position_, count, bytes_.size()); }
	size_t Remaining() const { return bytes_.size() - position_; }
	const uint8_t *Take(size_t count) {
		const uint8_t *data = bytes_.data() + position_;
		position_ += count;
		return data;
	}

private:
	const std::vector<uint8_t> &bytes_;
	size_t position_ = 0;
};

}  // namespace

std::string NormalizeGamePath(const std::string &path) {
	std::string normalized = path;
	for (char &c : normalized) {
		c = c == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	}
	return normalized;
}

Result<std::vector<StaticProp>> ParseStaticProps(const GameLump &lump) {
	auto props = std::make_unique<std::vector<StaticProp>>();
	if (lump.version < 0) {
		return {std::move(props), ""};
	}
	if (lump.version < kMinVersion) {
		return {nullptr, "static prop lump version " + std::to_string(lump.version) + ", only 4 and later are read"};
	}
	LumpReader reader(lump.bytes);
	if (!reader.Has(4)) {
		return {nullptr, "the static prop lump has no dictionary"};
	}
	int32_t nameCount = ReadI32(reader.Take(4));
	if (nameCount < 0 || !reader.Has(uint64_t(nameCount) * kNameLength + 4)) {
		return {nullptr, "the static prop dictionary runs past the lump"};
	}
	std::vector<std::string> names;
	names.reserve(size_t(nameCount));
	for (int32_t i = 0; i < nameCount; i++) {
		const char *name = reinterpret_cast<const char *>(reader.Take(kNameLength));
		names.push_back(NormalizeGamePath(std::string(name, strnlen(name, kNameLength))));
	}
	int32_t leafCount = ReadI32(reader.Take(4));
	if (leafCount < 0 || !reader.Has(uint64_t(leafCount) * 2 + 4)) {
		return {nullptr, "the static prop leaves run past the lump"};
	}
	reader.Take(size_t(leafCount) * 2);
	int32_t propCount = ReadI32(reader.Take(4));
	if (propCount < 0) {
		return {nullptr, "the static prop lump has a negative prop count"};
	}
	if (propCount == 0) {
		return {std::move(props), ""};
	}
	size_t recordSize = reader.Remaining() / size_t(propCount);
	if (recordSize < kMinRecordSize || reader.Remaining() % size_t(propCount) != 0) {
		return {nullptr, std::to_string(reader.Remaining()) + " bytes do not hold " + std::to_string(propCount) +
		                     " static props"};
	}
	props->reserve(size_t(propCount));
	for (int32_t i = 0; i < propCount; i++) {
		const uint8_t *record = reader.Take(recordSize);
		uint16_t type = uint16_t(record[24] | (record[25] << 8));
		if (type >= names.size()) {
			return {nullptr, "static prop " + std::to_string(i) + " names the missing model " + std::to_string(type)};
		}
		StaticProp prop;
		prop.model = names[type];
		prop.origin = ReadVec3(record);
		prop.angles = ReadVec3(record + 12);
		prop.solid = record[30];
		props->push_back(std::move(prop));
	}
	return {std::move(props), ""};
}

}  // namespace director::bsp
