// Copyright 2026 ETF2L Contributors, Dave
// Portions Copyright (C) 1997-2001 Id Software, Inc. (Quake 2, qcommon/cmodel.c),
// licensed under the GNU General Public License, version 2 or later.
//
// Record layouts: public/bspfile.h of the TF2 SDK.
#include "director/bsp/bsp_file.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>

#include "byte_range.h"
#include "director/bsp/displacement.h"
#include "director/bsp/lzma.h"

namespace director::bsp {

namespace {

constexpr int kLumpCount = 64;
constexpr size_t kHeaderSize = 8 + kLumpCount * 16 + 4;

// Lump indices of public/bspfile.h.
enum LumpIndex {
	kLumpEntities = 0,
	kLumpPlanes = 1,
	kLumpTexdata = 2,
	kLumpVertexes = 3,
	kLumpNodes = 5,
	kLumpTexinfo = 6,
	kLumpFaces = 7,
	kLumpLeafs = 10,
	kLumpEdges = 12,
	kLumpSurfEdges = 13,
	kLumpModels = 14,
	kLumpLeafBrushes = 17,
	kLumpBrushes = 18,
	kLumpBrushSides = 19,
	kLumpDispInfo = 26,
	kLumpDispVerts = 33,
	kLumpGameLump = 35,
	kLumpPakfile = 40,
};

// Record sizes of public/bspfile.h.
constexpr size_t kPlaneSize = 20;
constexpr size_t kVertexSize = 12;
constexpr size_t kTexdataSize = 32;
constexpr size_t kNodeSize = 32;
constexpr size_t kTexinfoSize = 72;
constexpr size_t kFaceSize = 56;
constexpr size_t kLeafVersion0Size = 56;  // with an ambient light cube
constexpr size_t kLeafVersion1Size = 32;
constexpr size_t kModelSize = 48;
constexpr size_t kBrushSize = 12;
constexpr size_t kBrushSideSize = 8;
constexpr size_t kDispInfoSize = 176;
constexpr size_t kDispVertSize = 20;
constexpr size_t kEdgeVertexSize = 2;  // dedge_t: two of them per edge
constexpr size_t kSurfEdgeSize = 4;
constexpr size_t kLeafBrushSize = 2;
constexpr size_t kGameLumpEntrySize = 16;  // dgamelump_t
constexpr int kGameLumpCompressed = 0x1;   // GAMELUMPFLAG_COMPRESSED
constexpr int kPlaneAnyZ = 5;  // PLANE_ANYZ of public/mathlib/mathlib.h, the last plane type
// GAMELUMP_STATIC_PROPS, the four-CC 'sprp' as an int.
constexpr int32_t kGameLumpStaticProps = ('s' << 24) | ('p' << 16) | ('r' << 8) | 'p';

struct ParseError : std::runtime_error {
	using std::runtime_error::runtime_error;
};

[[noreturn]] void Fail(const std::string &what) { throw ParseError(what); }

int32_t ReadI32(const uint8_t *data) {
	int32_t value;
	std::memcpy(&value, data, 4);
	return value;
}

uint16_t ReadU16(const uint8_t *data) { return static_cast<uint16_t>(data[0] | (data[1] << 8)); }

int16_t ReadI16(const uint8_t *data) { return static_cast<int16_t>(ReadU16(data)); }

float ReadF32(const uint8_t *data) {
	float value;
	std::memcpy(&value, data, 4);
	return value;
}

Vec3 ReadVec3(const uint8_t *data) { return {ReadF32(data), ReadF32(data + 4), ReadF32(data + 8)}; }

struct LumpEntry {
	size_t offset = 0;
	size_t length = 0;
	int version = 0;
	size_t uncompressedSize = 0;
};

// A lump's bytes, decompressed when stored with LZMA.
struct LumpBytes {
	std::vector<uint8_t> decompressed;
	const uint8_t *data = nullptr;
	size_t size = 0;
	int version = 0;
};

class Lumps {
public:
	explicit Lumps(const std::vector<uint8_t> &file) : file_(file) {
		if (file.size() < kHeaderSize || std::memcmp(file.data(), "VBSP", 4) != 0) {
			Fail("not a BSP file (no VBSP header)");
		}
		version_ = ReadI32(file.data() + 4);
		if (version_ != 20 && version_ != 21) {
			Fail("BSP version " + std::to_string(version_) + ", only 20 and 21 are read");
		}
		for (int i = 0; i < kLumpCount; i++) {
			const uint8_t *entry = file.data() + 8 + i * 16;
			int32_t offset = ReadI32(entry), length = ReadI32(entry + 4), uncompressed = ReadI32(entry + 12);
			if (offset < 0 || length < 0 || uncompressed < 0) {
				Fail("lump " + std::to_string(i) + " has a negative offset or size");
			}
			entries_[i] = {size_t(offset), size_t(length), ReadI32(entry + 8), size_t(uncompressed)};
			if (!detail::FitsIn(entries_[i].offset, entries_[i].length, file.size())) {
				Fail("lump " + std::to_string(i) + " extends past the end of the file");
			}
		}
	}

	int Version() const { return version_; }

	// The lump's bytes, at most maxSize of them. A compressed lump's size is
	// its directory entry's, checked before it is decompressed; the LZMA
	// header must not claim more.
	LumpBytes Bytes(int lump, size_t maxSize) {
		const LumpEntry &entry = entries_[lump];
		LumpBytes bytes;
		bytes.version = entry.version;
		const uint8_t *stored = file_.data() + entry.offset;
		bool isCompressed = entry.uncompressedSize != 0 && IsValveLzma(stored, entry.length);
		Spend("lump " + std::to_string(lump), isCompressed ? entry.uncompressedSize : entry.length, maxSize);
		if (!isCompressed) {
			bytes.data = stored;
			bytes.size = entry.length;
			return bytes;
		}
		std::string error = DecompressValveLzma(stored, entry.length, entry.uncompressedSize, bytes.decompressed);
		if (!error.empty()) {
			Fail("lump " + std::to_string(lump) + ": " + error);
		}
		if (bytes.decompressed.size() != entry.uncompressedSize) {
			Fail("lump " + std::to_string(lump) + " decompressed to " + std::to_string(bytes.decompressed.size()) +
			     " bytes, the directory says " + std::to_string(entry.uncompressedSize));
		}
		bytes.data = bytes.decompressed.data();
		bytes.size = bytes.decompressed.size();
		return bytes;
	}

	// The lump as at most maxCount records of `stride` bytes, each read by
	// `read`.
	template <typename T, typename ReadRecord>
	std::vector<T> Records(int lump, size_t stride, size_t maxCount, ReadRecord read) {
		LumpBytes bytes = Bytes(lump, maxCount * stride);
		return RecordsOf<T>(bytes, stride, lump, read);
	}

	template <typename T, typename ReadRecord>
	static std::vector<T> RecordsOf(const LumpBytes &bytes, size_t stride, int lump, ReadRecord read) {
		if (bytes.size % stride != 0) {
			Fail("lump " + std::to_string(lump) + " has " + std::to_string(bytes.size) +
			     " bytes, not a multiple of its record size " + std::to_string(stride));
		}
		std::vector<T> records;
		records.reserve(bytes.size / stride);
		for (size_t offset = 0; offset < bytes.size; offset += stride) {
			records.push_back(read(bytes.data + offset));
		}
		return records;
	}

	// One lump of the game lump directory, at most maxSize bytes, or version
	// -1 when the map has none. As public/bspfile.h says, a compressed game
	// lump's length is its decompressed size and its stored bytes run to the
	// next entry's offset (or the directory lump's end); they must be LZMA.
	GameLump GameLumpBytes(int32_t id, size_t maxSize) {
		const LumpEntry &directory = entries_[kLumpGameLump];
		GameLump lump;
		if (directory.length < 4) {
			return lump;
		}
		const uint8_t *data = file_.data() + directory.offset;
		int32_t count = ReadI32(data);
		if (count < 0 || !detail::FitsIn(4, uint64_t(count) * kGameLumpEntrySize, directory.length)) {
			Fail("the game lump directory lists more lumps than it holds");
		}
		uint64_t directoryEnd = uint64_t(directory.offset) + directory.length;
		for (int32_t i = 0; i < count; i++) {
			const uint8_t *entry = data + 4 + size_t(i) * kGameLumpEntrySize;
			if (ReadI32(entry) != id) {
				continue;
			}
			int flags = ReadU16(entry + 4);
			int32_t offset = ReadI32(entry + 8), length = ReadI32(entry + 12);
			std::string name = "game lump " + std::to_string(i);
			if (offset < 0 || length < 0) {
				Fail(name + " has a negative offset or size");
			}
			bool isCompressed = (flags & kGameLumpCompressed) != 0;
			uint64_t storedSize = uint64_t(length);
			if (isCompressed) {
				uint64_t storedEnd = directoryEnd;
				if (i + 1 < count) {
					int32_t next = ReadI32(entry + kGameLumpEntrySize + 8);
					storedEnd = next > offset ? uint64_t(next) : directoryEnd;
				}
				storedSize = storedEnd >= uint64_t(offset) ? storedEnd - uint64_t(offset) : 0;
			}
			if (!detail::FitsIn(uint64_t(offset), storedSize, file_.size())) {
				Fail(name + " extends past the end of the file");
			}
			const uint8_t *stored = file_.data() + offset;
			if (isCompressed && !IsValveLzma(stored, size_t(storedSize))) {
				Fail(name + " is flagged compressed but holds no LZMA data");
			}
			lump.version = ReadU16(entry + 6);
			Spend(name, size_t(length), maxSize);
			if (!isCompressed) {
				lump.bytes.assign(stored, stored + size_t(storedSize));
				return lump;
			}
			std::string error = DecompressValveLzma(stored, size_t(storedSize), size_t(length), lump.bytes);
			if (!error.empty()) {
				Fail(name + ": " + error);
			}
			if (lump.bytes.size() != size_t(length)) {
				Fail(name + " decompressed to " + std::to_string(lump.bytes.size()) + " bytes, the directory says " +
				     std::to_string(length));
			}
			return lump;
		}
		return lump;
	}

private:
	// Takes `size` bytes of the map's budget for a lump that may hold maxSize.
	void Spend(const std::string &lump, size_t size, size_t maxSize) {
		if (size > maxSize) {
			Fail(lump + " holds " + std::to_string(size) + " bytes, more than the " + std::to_string(maxSize) +
			     " it may");
		}
		if (size > budgetLeft_) {
			Fail(lump + " takes the map past the " + std::to_string(limits::kMapBytes) +
			     " bytes all its lumps may hold");
		}
		budgetLeft_ -= size;
	}

	const std::vector<uint8_t> &file_;
	int version_ = 0;
	LumpEntry entries_[kLumpCount];
	size_t budgetLeft_ = limits::kMapBytes;
};

Plane ReadPlane(const uint8_t *data) { return {ReadVec3(data), ReadF32(data + 12), ReadI32(data + 16)}; }

Node ReadNode(const uint8_t *data) {
	Node node;
	node.plane = ReadI32(data);
	node.children[0] = ReadI32(data + 4);
	node.children[1] = ReadI32(data + 8);
	return node;
}

TexInfo ReadTexInfo(const uint8_t *data) { return {ReadI32(data + 64), ReadI32(data + 68)}; }

Face ReadFace(const uint8_t *data) { return {ReadI32(data + 4), ReadI16(data + 8), ReadI16(data + 10), ReadI16(data + 12)}; }

Leaf ReadLeaf(const uint8_t *data) { return {ReadI32(data), ReadI16(data + 4), ReadU16(data + 24), ReadU16(data + 26)}; }

Model ReadModel(const uint8_t *data) { return {ReadVec3(data), ReadVec3(data + 12), ReadVec3(data + 24), ReadI32(data + 36)}; }

Brush ReadBrush(const uint8_t *data) { return {ReadI32(data), ReadI32(data + 4), ReadI32(data + 8)}; }

BrushSide ReadBrushSide(const uint8_t *data) {
	return {ReadU16(data), ReadI16(data + 2), ReadI16(data + 4), ReadI16(data + 6) != 0};
}

DispInfo ReadDispInfo(const uint8_t *data) { return {ReadVec3(data), ReadI32(data + 20), ReadI32(data + 24), ReadI32(data + 32)}; }

DispVert ReadDispVert(const uint8_t *data) { return {ReadVec3(data), ReadF32(data + 12), ReadF32(data + 16)}; }

std::string ReadEntityText(const LumpBytes &bytes) {
	const char *text = reinterpret_cast<const char *>(bytes.data);
	size_t length = bytes.size;
	while (length > 0 && text[length - 1] == '\0') {
		length--;
	}
	return std::string(text, length);
}

void ReadLumps(Lumps &lumps, BspFile &bsp) {
	bsp.version = lumps.Version();
	bsp.entities = ReadEntityText(lumps.Bytes(kLumpEntities, limits::kEntityBytes));
	bsp.planes = lumps.Records<Plane>(kLumpPlanes, kPlaneSize, limits::kPlanes, ReadPlane);
	LumpBytes texdata = lumps.Bytes(kLumpTexdata, limits::kTexdata * kTexdataSize);
	bsp.texdataCount = static_cast<int>(texdata.size / kTexdataSize);
	bsp.vertices = lumps.Records<Vec3>(kLumpVertexes, kVertexSize, limits::kVertices, ReadVec3);
	bsp.nodes = lumps.Records<Node>(kLumpNodes, kNodeSize, limits::kNodes, ReadNode);
	bsp.texinfos = lumps.Records<TexInfo>(kLumpTexinfo, kTexinfoSize, limits::kTexinfo, ReadTexInfo);
	bsp.faces = lumps.Records<Face>(kLumpFaces, kFaceSize, limits::kFaces, ReadFace);
	LumpBytes leaves = lumps.Bytes(kLumpLeafs, limits::kLeaves * kLeafVersion0Size);
	if (leaves.version != 0 && leaves.version != 1) {
		Fail("leaf lump version " + std::to_string(leaves.version) + ", only 0 and 1 are read");
	}
	size_t leafStride = leaves.version == 0 ? kLeafVersion0Size : kLeafVersion1Size;
	bsp.leaves = Lumps::RecordsOf<Leaf>(leaves, leafStride, kLumpLeafs, ReadLeaf);
	bsp.edges = lumps.Records<uint16_t>(kLumpEdges, kEdgeVertexSize, 2 * limits::kEdges, ReadU16);
	bsp.surfEdges = lumps.Records<int32_t>(kLumpSurfEdges, kSurfEdgeSize, limits::kSurfEdges, ReadI32);
	bsp.models = lumps.Records<Model>(kLumpModels, kModelSize, limits::kModels, ReadModel);
	bsp.leafBrushes = lumps.Records<uint16_t>(kLumpLeafBrushes, kLeafBrushSize, limits::kLeafBrushes, ReadU16);
	bsp.brushes = lumps.Records<Brush>(kLumpBrushes, kBrushSize, limits::kBrushes, ReadBrush);
	bsp.brushSides = lumps.Records<BrushSide>(kLumpBrushSides, kBrushSideSize, limits::kBrushSides, ReadBrushSide);
	bsp.dispInfos = lumps.Records<DispInfo>(kLumpDispInfo, kDispInfoSize, limits::kDispInfos, ReadDispInfo);
	bsp.dispVerts = lumps.Records<DispVert>(kLumpDispVerts, kDispVertSize, limits::kDispVerts, ReadDispVert);
	bsp.staticProps = lumps.GameLumpBytes(kGameLumpStaticProps, limits::kStaticPropBytes);
	LumpBytes pakfile = lumps.Bytes(kLumpPakfile, limits::kPakfileBytes);
	bsp.pakfile.assign(pakfile.data, pakfile.data + pakfile.size);
}

bool IsIndex(int64_t index, size_t count) { return index >= 0 && static_cast<uint64_t>(index) < count; }

void CheckCount(const char *what, size_t count, size_t limit) {
	if (count > limit) {
		Fail("the map has " + std::to_string(count) + " " + what + ", more than the " + std::to_string(limit) +
		     " it may");
	}
}

// The record counts against limits (Lumps::Bytes already bounded each lump's
// bytes before anything was allocated for its records).
void CheckCounts(const BspFile &bsp) {
	CheckCount("planes", bsp.planes.size(), limits::kPlanes);
	CheckCount("textures", size_t(bsp.texdataCount), limits::kTexdata);
	CheckCount("vertices", bsp.vertices.size(), limits::kVertices);
	CheckCount("nodes", bsp.nodes.size(), limits::kNodes);
	CheckCount("texinfos", bsp.texinfos.size(), limits::kTexinfo);
	CheckCount("faces", bsp.faces.size(), limits::kFaces);
	CheckCount("leaves", bsp.leaves.size(), limits::kLeaves);
	CheckCount("edges", bsp.edges.size() / 2, limits::kEdges);
	CheckCount("surface edges", bsp.surfEdges.size(), limits::kSurfEdges);
	CheckCount("models", bsp.models.size(), limits::kModels);
	CheckCount("leaf brushes", bsp.leafBrushes.size(), limits::kLeafBrushes);
	CheckCount("brushes", bsp.brushes.size(), limits::kBrushes);
	CheckCount("brush sides", bsp.brushSides.size(), limits::kBrushSides);
	CheckCount("displacements", bsp.dispInfos.size(), limits::kDispInfos);
	CheckCount("displacement vertices", bsp.dispVerts.size(), limits::kDispVerts);
}

// The plane types of public/mathlib/mathlib.h: an axial plane (PLANE_X to
// PLANE_Z) has a normal of exactly 1 or -1 on its axis and 0 on the others,
// as vbsp's plane types are made; the world reads an axial plane's distance
// from that one coordinate.
void CheckPlanes(const BspFile &bsp) {
	for (size_t i = 0; i < bsp.planes.size(); i++) {
		const Plane &plane = bsp.planes[i];
		if (plane.type < 0 || plane.type > kPlaneAnyZ) {
			Fail("plane " + std::to_string(i) + " has the unknown type " + std::to_string(plane.type));
		}
		if (plane.type > 2) {
			continue;
		}
		for (int axis = 0; axis < 3; axis++) {
			float component = std::fabs(plane.normal[axis]);
			if (component != (axis == plane.type ? 1.0f : 0.0f)) {
				Fail("plane " + std::to_string(i) + " is of axial type " + std::to_string(plane.type) +
				     " but its normal is not that axis");
			}
		}
	}
}

// The nodes form one tree below each model's head node (dmodel_t's
// headnode), as vbsp writes them depth first: every child comes after its
// parent, every node other than a head node is the child of exactly one
// node, a head node of none, and no path down is deeper than
// limits::kTreeDepth. That bounds every walk down the tree by the node count
// and its stack by the depth. An axial node plane faces along its axis, as
// the walks' Quake 2 shortcut (the point's coordinate minus the distance)
// reads it.
void CheckNodeTree(const BspFile &bsp) {
	std::vector<uint8_t> parentCount(bsp.nodes.size(), 0);
	std::vector<bool> isHead(bsp.nodes.size(), false);
	for (size_t i = 0; i < bsp.models.size(); i++) {
		int head = bsp.models[i].headNode;
		if (!IsIndex(head, bsp.nodes.size())) {
			Fail("model " + std::to_string(i) + "'s head node " + std::to_string(head) + " is missing");
		}
		isHead[size_t(head)] = true;
	}
	std::vector<uint16_t> depth(bsp.nodes.size(), 0);
	for (size_t i = 0; i < bsp.nodes.size(); i++) {
		const Node &node = bsp.nodes[i];
		if (!IsIndex(node.plane, bsp.planes.size())) Fail("node " + std::to_string(i) + " references a missing plane");
		const Plane &plane = bsp.planes[size_t(node.plane)];
		if (plane.type <= 2 && plane.normal[plane.type] != 1.0f) {
			Fail("node " + std::to_string(i) + "'s axial plane faces against its axis");
		}
		bool hasParent = parentCount[i] != 0;
		if (isHead[i] == hasParent) {
			Fail("node " + std::to_string(i) + (hasParent ? " is a model's head node and a child of another node"
			                                              : " is neither a model's head node nor any node's child"));
		}
		for (int child : node.children) {
			bool inRange = child >= 0 ? (size_t(child) > i && size_t(child) < bsp.nodes.size())
			                          : IsIndex(-1 - int64_t(child), bsp.leaves.size());
			if (!inRange) Fail("node " + std::to_string(i) + " references child " + std::to_string(child));
			if (child < 0) {
				continue;
			}
			if (++parentCount[size_t(child)] > 1) Fail("node " + std::to_string(child) + " has more than one parent");
			depth[size_t(child)] = uint16_t(depth[i] + 1);
			if (depth[size_t(child)] >= limits::kTreeDepth) {
				Fail("the node tree is deeper than " + std::to_string(limits::kTreeDepth) + " at node " +
				     std::to_string(child));
			}
		}
	}
}

// The leaves below the world model's head node, the only ones the world's
// collision walks into. The engine checks no leaf's brush list when it
// loads a map (CollisionBSPData_LoadLeafBrushes) and reads one only while
// tracing that leaf's model; a brush entity's leaves may list brushes the
// file lacks (mge_ammomod's last brush model lists 16 of them), so only the
// world's leaves need theirs. Bounded by the node count: CheckNodeTree made
// the nodes a tree.
std::vector<bool> WorldLeaves(const BspFile &bsp) {
	std::vector<bool> isWorldLeaf(bsp.leaves.size(), false);
	std::vector<int> nodes = {bsp.models[0].headNode};
	while (!nodes.empty()) {
		const Node &node = bsp.nodes[size_t(nodes.back())];
		nodes.pop_back();
		for (int child : node.children) {
			if (child < 0) {
				isWorldLeaf[size_t(-1 - int64_t(child))] = true;
			} else {
				nodes.push_back(child);
			}
		}
	}
	return isWorldLeaf;
}

bool IsWithinWorld(Vec3 position) {
	for (int axis = 0; axis < 3; axis++) {
		// False for NaN as well.
		if (!(std::fabs(position[axis]) <= limits::kDispCoordinate)) {
			return false;
		}
	}
	return true;
}

// Every displacement the world builds lies within limits::kDispCoordinate:
// its start position, its base face's corners and every vertex of its
// surface. One far outside the world would straddle every node's plane and
// be listed in every leaf.
void CheckDisplacementPositions(const BspFile &bsp) {
	for (const detail::DispSource &source : detail::DisplacementSourcesOf(bsp)) {
		std::vector<Vec3> surface = detail::SurfaceVerticesOf(source);
		bool isWithinWorld = IsWithinWorld(source.startPosition) &&
		                     std::all_of(std::begin(source.corners), std::end(source.corners), IsWithinWorld) &&
		                     std::all_of(surface.begin(), surface.end(), IsWithinWorld);
		if (!isWithinWorld) {
			Fail("displacement " + std::to_string(source.dispInfo) + " reaches beyond the world's coordinates");
		}
	}
}

// The load errors of Quake 2's CMod_Load* (a map without planes, nodes,
// leaves, models or texinfo, or whose leaf 0 is not solid) and the cross
// references the world follows.
void CheckReferences(const BspFile &bsp) {
	CheckCounts(bsp);
	if (bsp.planes.empty()) Fail("the map has no planes");
	if (bsp.nodes.empty()) Fail("the map has no nodes");
	if (bsp.leaves.empty()) Fail("the map has no leaves");
	if (bsp.models.empty()) Fail("the map has no world model");
	if (bsp.texinfos.empty()) Fail("the map has no texinfo");
	if (bsp.texdataCount < 1) Fail("the map has no textures");
	if (bsp.leaves[0].contents != 1) Fail("leaf 0 is not CONTENTS_SOLID");
	CheckPlanes(bsp);
	CheckNodeTree(bsp);
	std::vector<bool> isWorldLeaf = WorldLeaves(bsp);
	for (size_t i = 0; i < bsp.leaves.size(); i++) {
		const Leaf &leaf = bsp.leaves[i];
		if (size_t(leaf.firstLeafBrush) + leaf.numLeafBrushes > bsp.leafBrushes.size()) {
			Fail("leaf " + std::to_string(i) + " lists leaf brushes out of range");
		}
		if (!isWorldLeaf[i]) {
			continue;
		}
		for (size_t entry = leaf.firstLeafBrush; entry < size_t(leaf.firstLeafBrush) + leaf.numLeafBrushes; entry++) {
			uint16_t brush = bsp.leafBrushes[entry];
			if (brush >= bsp.brushes.size()) {
				Fail("leaf " + std::to_string(i) + " lists the missing brush " + std::to_string(brush));
			}
		}
	}
	for (size_t i = 0; i < bsp.brushes.size(); i++) {
		const Brush &brush = bsp.brushes[i];
		if (brush.firstSide < 0 || brush.numSides < 0 ||
		    !detail::FitsIn(uint64_t(brush.firstSide), uint64_t(brush.numSides), bsp.brushSides.size())) {
			Fail("brush " + std::to_string(i) + " references sides out of range");
		}
	}
	for (const BrushSide &side : bsp.brushSides) {
		if (side.plane >= bsp.planes.size()) Fail("a brush side references a missing plane");
		if (side.texinfo >= int(bsp.texinfos.size())) Fail("a brush side references a missing texinfo");
	}
	for (uint16_t vertex : bsp.edges) {
		if (vertex >= bsp.vertices.size()) Fail("an edge references a missing vertex");
	}
	for (int32_t surfEdge : bsp.surfEdges) {
		if (surfEdge == INT32_MIN || !IsIndex(surfEdge < 0 ? -int64_t(surfEdge) : surfEdge, bsp.edges.size() / 2)) {
			Fail("a surface edge references a missing edge");
		}
	}
	for (size_t i = 0; i < bsp.faces.size(); i++) {
		const Face &face = bsp.faces[i];
		if (face.dispinfo == -1) continue;
		if (face.firstEdge < 0 || face.numEdges < 0 ||
		    !detail::FitsIn(uint64_t(face.firstEdge), uint64_t(face.numEdges), bsp.surfEdges.size())) {
			Fail("face " + std::to_string(i) + " references surface edges out of range");
		}
	}
	size_t dispVertsNeeded = 0;
	for (size_t i = 0; i < bsp.dispInfos.size(); i++) {
		int power = bsp.dispInfos[i].power;
		if (power < 2 || power > 4) Fail("displacement " + std::to_string(i) + " has power " + std::to_string(power));
		size_t side = (size_t{1} << power) + 1;
		dispVertsNeeded += side * side;
	}
	if (dispVertsNeeded > bsp.dispVerts.size()) Fail("the displacements need more vertices than the map has");
	CheckDisplacementPositions(bsp);
}

}  // namespace

Result<BspFile> BspFile::Parse(const std::vector<uint8_t> &bytes) {
	Result<BspFile> result;
	try {
		auto bsp = std::make_unique<BspFile>();
		Lumps lumps(bytes);
		ReadLumps(lumps, *bsp);
		CheckReferences(*bsp);
		result.value = std::move(bsp);
	} catch (const ParseError &error) {
		result.error = error.what();
	} catch (const std::exception &error) {
		result.error = std::string("cannot read the map: ") + error.what();
	}
	return result;
}

Result<BspFile> BspFile::Read(const std::string &path) {
	std::optional<std::vector<uint8_t>> bytes = ReadFileBytes(path);
	if (!bytes) {
		return {nullptr, "cannot read " + path};
	}
	Result<BspFile> result = Parse(*bytes);
	if (!result) {
		result.error = path + ": " + result.error;
	}
	return result;
}

std::optional<std::vector<uint8_t>> ReadFileBytes(const std::string &path) {
	std::ifstream file(path, std::ios::binary | std::ios::ate);
	if (!file) {
		return std::nullopt;
	}
	std::streamsize size = file.tellg();
	if (size < 0) {
		return std::nullopt;
	}
	file.seekg(0);
	std::vector<uint8_t> bytes(static_cast<size_t>(size));
	if (!file.read(reinterpret_cast<char *>(bytes.data()), size)) {
		return std::nullopt;
	}
	return bytes;
}

}  // namespace director::bsp
