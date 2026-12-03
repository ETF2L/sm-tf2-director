// Copyright 2026 ETF2L Contributors, Dave
//
// Files of the formats bsp/ reads, built in memory for tests of how it takes
// broken ones: a BSP file of chosen lumps (with a game lump directory), a
// zip of stored entries, a .phy whose ledge tree is laid out by hand and a
// studio model header with a hull.
#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "director/math.h"

namespace bsptest {

using Bytes = std::vector<uint8_t>;

inline void PutI32(Bytes &bytes, size_t at, int32_t value) {
	if (bytes.size() < at + 4) bytes.resize(at + 4);
	std::memcpy(&bytes[at], &value, 4);
}

inline void PutU16(Bytes &bytes, size_t at, uint16_t value) {
	if (bytes.size() < at + 2) bytes.resize(at + 2);
	std::memcpy(&bytes[at], &value, 2);
}

inline void PutF32(Bytes &bytes, size_t at, float value) {
	if (bytes.size() < at + 4) bytes.resize(at + 4);
	std::memcpy(&bytes[at], &value, 4);
}

inline void PutVec3(Bytes &bytes, size_t at, director::Vec3 value) {
	PutF32(bytes, at, value.x);
	PutF32(bytes, at + 4, value.y);
	PutF32(bytes, at + 8, value.z);
}

// Lump indices and record sizes of public/bspfile.h.
enum Lump {
	kEntities = 0,
	kPlanes = 1,
	kTexdata = 2,
	kVertices = 3,
	kNodes = 5,
	kTexinfo = 6,
	kFaces = 7,
	kLeaves = 10,
	kEdges = 12,
	kSurfEdges = 13,
	kModels = 14,
	kLeafBrushes = 17,
	kBrushes = 18,
	kBrushSides = 19,
	kDispInfo = 26,
	kDispVerts = 33,
	kGameLump = 35,
	kPakfile = 40,
};

struct PlaneRecord {
	director::Vec3 normal;
	float dist = 0.0f;
	int type = 0;
};

struct NodeRecord {
	int plane = 0;
	int front = 0;
	int back = 0;
};

inline Bytes PlaneLump(const std::vector<PlaneRecord> &planes) {
	Bytes bytes;
	for (size_t i = 0; i < planes.size(); i++) {
		PutVec3(bytes, i * 20, planes[i].normal);
		PutF32(bytes, i * 20 + 12, planes[i].dist);
		PutI32(bytes, i * 20 + 16, planes[i].type);
	}
	return bytes;
}

inline Bytes NodeLump(const std::vector<NodeRecord> &nodes) {
	Bytes bytes(nodes.size() * 32, 0);
	for (size_t i = 0; i < nodes.size(); i++) {
		PutI32(bytes, i * 32, nodes[i].plane);
		PutI32(bytes, i * 32 + 4, nodes[i].front);
		PutI32(bytes, i * 32 + 8, nodes[i].back);
	}
	return bytes;
}

// Version 1 leaves (32 bytes): contents and cluster, no brushes.
inline Bytes LeafLump(const std::vector<int> &contents) {
	Bytes bytes(contents.size() * 32, 0);
	for (size_t i = 0; i < contents.size(); i++) {
		PutI32(bytes, i * 32, contents[i]);
		PutU16(bytes, i * 32 + 4, contents[i] == 1 ? 0xffff : 0);  // solid leaves have no cluster
	}
	return bytes;
}

// The head nodes of the models (dmodel_t, 48 bytes each).
inline Bytes ModelLump(const std::vector<int> &headNodes) {
	Bytes bytes(headNodes.size() * 48, 0);
	for (size_t i = 0; i < headNodes.size(); i++) {
		PutI32(bytes, i * 48 + 36, headNodes[i]);
	}
	return bytes;
}

// One entry of the game lump directory and its data. `length` replaces the
// data's size in the entry when it is not negative.
struct GameLumpSpec {
	int32_t id = ('s' << 24) | ('p' << 16) | ('r' << 8) | 'p';
	uint16_t flags = 0;
	uint16_t version = 10;
	Bytes data;
	int64_t length = -1;
};

class BspBuilder {
public:
	void SetLump(int lump, Bytes data, int version = 0, int32_t uncompressedSize = 0) {
		lumps_[lump] = {std::move(data), version, uncompressedSize};
	}
	void SetGameLumps(std::vector<GameLumpSpec> gameLumps) { gameLumps_ = std::move(gameLumps); }
	// Makes the directory entry of a lump claim `length` bytes.
	void OverrideLength(int lump, int32_t length) { lengths_[lump] = length; }

	Bytes Build() const {
		Bytes file(kHeaderSize, 0);
		std::memcpy(file.data(), "VBSP", 4);
		PutI32(file, 4, 20);
		for (const auto &[index, lump] : lumps_) {
			Place(file, index, lump.data, lump.version, lump.uncompressedSize);
		}
		if (!gameLumps_.empty()) {
			size_t directoryOffset = file.size();
			size_t dataOffset = directoryOffset + 4 + gameLumps_.size() * 16;
			Bytes directory(4 + gameLumps_.size() * 16, 0);
			PutI32(directory, 0, int32_t(gameLumps_.size()));
			Bytes data;
			for (size_t i = 0; i < gameLumps_.size(); i++) {
				const GameLumpSpec &spec = gameLumps_[i];
				size_t entry = 4 + i * 16;
				PutI32(directory, entry, spec.id);
				PutU16(directory, entry + 4, spec.flags);
				PutU16(directory, entry + 6, spec.version);
				PutI32(directory, entry + 8, int32_t(dataOffset + data.size()));
				PutI32(directory, entry + 12, int32_t(spec.length >= 0 ? spec.length : int64_t(spec.data.size())));
				data.insert(data.end(), spec.data.begin(), spec.data.end());
			}
			directory.insert(directory.end(), data.begin(), data.end());
			Place(file, kGameLump, directory, 0, 0);
		}
		return file;
	}

private:
	static constexpr size_t kHeaderSize = 8 + 64 * 16 + 4;
	struct LumpData {
		Bytes data;
		int version = 0;
		int32_t uncompressedSize = 0;
	};

	void Place(Bytes &file, int index, const Bytes &data, int version, int32_t uncompressedSize) const {
		size_t offset = file.size();
		file.insert(file.end(), data.begin(), data.end());
		size_t entry = 8 + size_t(index) * 16;
		auto length = lengths_.find(index);
		PutI32(file, entry, int32_t(offset));
		PutI32(file, entry + 4, length != lengths_.end() ? length->second : int32_t(data.size()));
		PutI32(file, entry + 8, version);
		PutI32(file, entry + 12, uncompressedSize);
	}

	std::map<int, LumpData> lumps_;
	std::map<int, int32_t> lengths_;
	std::vector<GameLumpSpec> gameLumps_;
};

// The smallest map BspFile::Parse takes: the plane x = 0 with an empty leaf
// in front and the solid leaf 0 behind, one texture and the world model.
inline BspBuilder MinimalMap() {
	BspBuilder map;
	map.SetLump(kPlanes, PlaneLump({{{1, 0, 0}, 0.0f, 0}}));
	map.SetLump(kTexdata, Bytes(32, 0));
	map.SetLump(kNodes, NodeLump({{0, -2, -1}}));
	map.SetLump(kTexinfo, Bytes(72, 0));
	map.SetLump(kLeaves, LeafLump({1, 0}), 1);
	map.SetLump(kModels, ModelLump({0}));
	return map;
}

// A zip archive (PKWARE's APPNOTE.TXT) of stored entries.
inline Bytes StoredZip(const std::vector<std::pair<std::string, Bytes>> &entries) {
	Bytes zip, directory;
	for (const auto &[name, data] : entries) {
		size_t local = zip.size();
		Bytes header(30, 0);
		PutI32(header, 0, 0x04034b50);
		PutI32(header, 18, int32_t(data.size()));
		PutI32(header, 22, int32_t(data.size()));
		PutU16(header, 26, uint16_t(name.size()));
		zip.insert(zip.end(), header.begin(), header.end());
		zip.insert(zip.end(), name.begin(), name.end());
		zip.insert(zip.end(), data.begin(), data.end());
		Bytes entry(46, 0);
		PutI32(entry, 0, 0x02014b50);
		PutI32(entry, 20, int32_t(data.size()));
		PutI32(entry, 24, int32_t(data.size()));
		PutU16(entry, 28, uint16_t(name.size()));
		PutI32(entry, 42, int32_t(local));
		directory.insert(directory.end(), entry.begin(), entry.end());
		directory.insert(directory.end(), name.begin(), name.end());
	}
	size_t directoryOffset = zip.size();
	zip.insert(zip.end(), directory.begin(), directory.end());
	Bytes end(22, 0);
	PutI32(end, 0, 0x06054b50);
	PutU16(end, 8, uint16_t(entries.size()));
	PutU16(end, 10, uint16_t(entries.size()));
	PutI32(end, 12, int32_t(directory.size()));
	PutI32(end, 16, int32_t(directoryOffset));
	zip.insert(zip.end(), end.begin(), end.end());
	return zip;
}

// A studio model header (studiohdr_t, version 48) with its hull box.
inline Bytes StudioModel(director::Vec3 hullMins, director::Vec3 hullMaxs) {
	Bytes mdl(128, 0);
	std::memcpy(mdl.data(), "IDST", 4);
	PutI32(mdl, 4, 48);
	PutVec3(mdl, 104, hullMins);
	PutVec3(mdl, 116, hullMaxs);
	return mdl;
}

// A .phy of one legacy compact surface (no VPHY header) whose ledge tree
// nodes are given as their right offsets (0 for a leaf) at 28 byte steps
// from the surface's offset 48; every leaf names the same ledge of
// `triangles` triangles over `triangles` + 2 points.
inline Bytes CollisionModelFile(const std::vector<int32_t> &rightOffsets, int triangles) {
	const size_t root = 48, nodeSize = 28;
	size_t ledge = root + nodeSize * rightOffsets.size();
	size_t points = ledge + 16 + 16 * size_t(triangles);
	Bytes surface(points + 16 * size_t(triangles + 2), 0);
	std::memcpy(&surface[44], "IVPS", 4);
	PutI32(surface, 32, int32_t(root));
	for (size_t i = 0; i < rightOffsets.size(); i++) {
		size_t node = root + nodeSize * i;
		PutI32(surface, node, rightOffsets[i]);
		if (rightOffsets[i] == 0) PutI32(surface, node + 4, int32_t(ledge - node));
	}
	PutI32(surface, ledge, int32_t(points - ledge));
	PutU16(surface, ledge + 12, uint16_t(triangles));
	for (int i = 0; i < triangles; i++) {
		for (int corner = 0; corner < 3; corner++) {
			PutI32(surface, ledge + 16 + 16 * size_t(i) + 4 + 4 * size_t(corner), i + corner);
		}
	}
	for (int i = 0; i < triangles + 2; i++) {
		float angle = float(i) * 0.7f;
		director::Vec3 point{std::cos(angle) * 0.1f, float(i % 3) * 0.05f, std::sin(angle) * 0.1f};
		PutVec3(surface, points + 16 * size_t(i), point);
	}
	Bytes phy(16, 0);
	PutI32(phy, 0, 16);
	PutI32(phy, 8, 1);
	PutI32(phy, 16, int32_t(surface.size()));
	phy.insert(phy.end(), surface.begin(), surface.end());
	return phy;
}

}  // namespace bsptest
