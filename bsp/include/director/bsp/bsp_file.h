// Copyright 2026 ETF2L Contributors, Dave
//
// The lumps of a Source engine BSP file (TF2: versions 20 and 21, little
// endian) that collision and the map's entities need, read into typed records
// as public/bspfile.h of the TF2 SDK lays them out. LZMA compressed lumps are
// decompressed (most TF2 maps compress every lump).
//
// The load errors follow Quake 2's CMod_Load* (qcommon/cmodel.c).
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "director/math.h"

namespace director::bsp {

// A loaded value or what went wrong; nothing in this library throws out of it.
template <typename T>
struct Result {
	std::unique_ptr<T> value;  // null on failure
	std::string error;         // empty on success

	explicit operator bool() const { return value != nullptr; }
};

// A whole file's bytes, or nothing when it cannot be read.
std::optional<std::vector<uint8_t>> ReadFileBytes(const std::string &path);

// The most a map may hold, checked before anything is allocated for it.
// The record counts are four times the MAX_MAP_* of public/bspfile.h: TF2's
// own maps already go past some of those (cp_holyhell has 69778 brush sides
// and 2601 displacements against 65536 and 2048), so the game's limits are
// higher than the SDK's headers say. Over the 303 maps of a TF2 client's
// tf/maps the largest count is 1.27 times its MAX_MAP_*, the deepest node
// tree 100 levels, the largest entity lump 1.5 MB, static prop lump 0.4 MB
// and pakfile 131 MB.
namespace limits {
constexpr size_t kHeadroom = 4;
constexpr size_t kPlanes = 65536 * kHeadroom;       // MAX_MAP_PLANES
constexpr size_t kTexdata = 2048 * kHeadroom;       // MAX_MAP_TEXDATA
constexpr size_t kVertices = 65536 * kHeadroom;     // MAX_MAP_VERTS
constexpr size_t kNodes = 65536 * kHeadroom;        // MAX_MAP_NODES
constexpr size_t kTexinfo = 12288 * kHeadroom;      // MAX_MAP_TEXINFO
constexpr size_t kFaces = 65536 * kHeadroom;        // MAX_MAP_FACES
constexpr size_t kLeaves = 65536 * kHeadroom;       // MAX_MAP_LEAFS
constexpr size_t kEdges = 256000 * kHeadroom;       // MAX_MAP_EDGES
constexpr size_t kSurfEdges = 512000 * kHeadroom;   // MAX_MAP_SURFEDGES
constexpr size_t kModels = 1024 * kHeadroom;        // MAX_MAP_MODELS
constexpr size_t kLeafBrushes = 65536 * kHeadroom;  // MAX_MAP_LEAFBRUSHES
constexpr size_t kBrushes = 8192 * kHeadroom;       // MAX_MAP_BRUSHES
constexpr size_t kBrushSides = 65536 * kHeadroom;   // MAX_MAP_BRUSHSIDES
constexpr size_t kDispInfos = 2048 * kHeadroom;     // MAX_MAP_DISPINFO
constexpr size_t kDispVerts = kDispInfos * 17 * 17;  // MAX_MAP_DISP_VERTS: (2^4 + 1)^2 per displacement
// The entries of the leaves' displacement lists together: a displacement is
// listed in every leaf its bounds reach into. The most over the client's maps
// is 34168 (pl_patagonia), so this leaves a margin of 30.
constexpr size_t kDispLeafEntries = size_t{1} << 20;
// How far from the origin a displacement's positions may lie on any axis:
// COORD_EXTENT of public/worldsize.h, twice the MAX_COORD_INTEGER entities
// must stay within. The client's maps reach 18496 (cp_holyhell), past
// MAX_COORD_INTEGER but well within this.
constexpr float kDispCoordinate = 2 * 16384.0f;
// How deep the node tree may go below a model's head node; the world's
// walks down it recurse at most this deep.
constexpr size_t kTreeDepth = 1024;
constexpr size_t kEntityBytes = size_t{16} << 20;
constexpr size_t kStaticPropBytes = size_t{64} << 20;
// Every lump read, decompressed, together.
constexpr size_t kMapBytes = size_t{512} << 20;
constexpr size_t kPakfileBytes = kMapBytes;
}  // namespace limits

// dplane_t: type 0 to 2 is axial along x, y or z with a normal of exactly 1
// or -1 on that axis (+1 on the planes of nodes), 3 to 5 is any other plane
// closest to x, y or z (PLANE_X to PLANE_ANYZ of public/mathlib/mathlib.h).
struct Plane {
	Vec3 normal;
	float dist = 0.0f;
	int type = 0;
};

// dnode_t: a negative child is the leaf -1 - child.
struct Node {
	int plane = 0;
	int children[2] = {0, 0};
};

// The fields of dleaf_t (versions 0 and 1) collision reads.
struct Leaf {
	int contents = 0;
	int cluster = 0;
	uint16_t firstLeafBrush = 0;
	uint16_t numLeafBrushes = 0;
};

// dbrush_t
struct Brush {
	int firstSide = 0;
	int numSides = 0;
	int contents = 0;
};

// dbrushside_t
struct BrushSide {
	uint16_t plane = 0;
	int16_t texinfo = 0;
	int16_t dispinfo = 0;
	bool bevel = false;
};

// The fields of texinfo_t collision reads.
struct TexInfo {
	int flags = 0;
	int texdata = 0;
};

// dmodel_t: model 0 is the world.
struct Model {
	Vec3 mins, maxs, origin;
	int headNode = 0;
};

// The fields of dface_t a displacement's base face needs.
struct Face {
	int firstEdge = 0;
	int numEdges = 0;
	int texinfo = 0;
	int dispinfo = -1;
};

// The fields of ddispinfo_t collision reads.
struct DispInfo {
	Vec3 startPosition;
	int power = 0;
	int minTess = 0;  // with the high bit set, the SURF_NO*_COLL flags instead
	int contents = 0;
};

// A lump of the game lump directory (dgamelump_t), decompressed.
struct GameLump {
	int version = -1;  // -1: the map has none
	std::vector<uint8_t> bytes;
};

// CDispVert
struct DispVert {
	Vec3 vector;
	float dist = 0.0f;
	float alpha = 0.0f;
};

struct BspFile {
	int version = 0;
	std::string entities;  // the entity lump's text
	std::vector<Plane> planes;
	int texdataCount = 0;
	std::vector<Vec3> vertices;
	std::vector<Node> nodes;
	std::vector<TexInfo> texinfos;
	std::vector<Face> faces;
	std::vector<Leaf> leaves;
	std::vector<uint16_t> edges;  // two vertex indices per edge
	std::vector<int32_t> surfEdges;
	std::vector<Model> models;
	std::vector<uint16_t> leafBrushes;  // in range only where a world leaf lists them
	std::vector<Brush> brushes;
	std::vector<BrushSide> brushSides;
	std::vector<DispInfo> dispInfos;
	std::vector<DispVert> dispVerts;
	GameLump staticProps;          // the game lump 'sprp'
	std::vector<uint8_t> pakfile;  // the pakfile lump: a zip of files packed into the map

	// Parses a whole file's bytes within `limits` and checks what the world
	// relies on, so it can index and walk without checks: every cross
	// reference collision follows is in range, the plane types match their
	// normals, the nodes form one tree per model, each node below the
	// model's head node the child of exactly one node that comes before it,
	// at most limits::kTreeDepth deep, and every displacement's start
	// position, base face corners and surface lie within
	// limits::kDispCoordinate. A file that breaks any of it is an error,
	// never a crash or a hang. Of the leaves' brush lists only those of the
	// world model's leaves are checked, the ones the world traces: as in the
	// engine, a brush entity's leaves may list brushes the file lacks.
	static Result<BspFile> Parse(const std::vector<uint8_t> &bytes);
	static Result<BspFile> Read(const std::string &path);
};

}  // namespace director::bsp
