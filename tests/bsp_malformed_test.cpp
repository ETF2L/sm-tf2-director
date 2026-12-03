// Copyright 2026 ETF2L Contributors, Dave
//
// The readers of bsp/ against broken files built in memory (bsp_bytes.h):
// each returns an error that says what is wrong, none crashes or hangs.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "bsp_bytes.h"
#include "director/bsp/bsp_world.h"
#include "director/bsp/entities.h"
#include "director/bsp/game_files.h"
#include "director/bsp/lzma.h"
#include "director/bsp/map.h"
#include "director/bsp/pak_file.h"
#include "director/bsp/prop_model.h"
#include "director/bsp/static_props.h"
#include "director/bsp/vpk.h"
#include "test.h"

namespace {

using bsptest::Bytes;
using director::bsp::BspFile;
using director::bsp::Result;

bool Contains(const std::string &text, const std::string &part) { return text.find(part) != std::string::npos; }

// The parse's error, or "parsed" when the file parses.
std::string ParseError(const Bytes &bytes) {
	Result<BspFile> result = BspFile::Parse(bytes);
	return result ? "parsed" : result.error;
}

// A map whose nodes are a chain down the plane x = 0: node i has node i + 1
// in front (the last one the empty leaf 1) and `back` behind, node i + 1 for
// a DAG whose two children are one node, else the solid leaf 0.
Bytes ChainMap(int nodeCount, bool isDag) {
	std::vector<bsptest::NodeRecord> nodes;
	for (int i = 0; i < nodeCount; i++) {
		bool isLast = i + 1 == nodeCount;
		nodes.push_back({0, isLast ? -2 : i + 1, isDag && !isLast ? i + 1 : -1});
	}
	bsptest::BspBuilder map = bsptest::MinimalMap();
	map.SetLump(bsptest::kNodes, bsptest::NodeLump(nodes));
	return map.Build();
}

// A map whose nodes are a balanced tree of nodeCount nodes, each on the plane
// x = 0, so that a box across x = 0 reaches into every leaf, with dispCount
// displacements of power 2 on one square face from -half to half on x and y,
// whose start position is the face's first corner unless given; the first
// vertex of each is pushed `lift` units up.
Bytes DisplacementMap(int nodeCount, int dispCount, float half, float lift = 0.0f,
                      std::optional<director::Vec3> startPosition = std::nullopt) {
	std::vector<bsptest::NodeRecord> nodes;
	int nextLeaf = 1;
	for (int i = 0; i < nodeCount; i++) {
		int front = 2 * i + 1 < nodeCount ? 2 * i + 1 : -1 - nextLeaf++;
		int back = 2 * i + 2 < nodeCount ? 2 * i + 2 : -1 - nextLeaf++;
		nodes.push_back({0, front, back});
	}
	std::vector<int> contents(size_t(nextLeaf), 0);
	contents[0] = 1;
	bsptest::BspBuilder map = bsptest::MinimalMap();
	map.SetLump(bsptest::kNodes, bsptest::NodeLump(nodes));
	map.SetLump(bsptest::kLeaves, bsptest::LeafLump(contents), 1);
	const director::Vec3 corners[4] = {{-half, -half, 0}, {half, -half, 0}, {half, half, 0}, {-half, half, 0}};
	Bytes vertices, edges, surfEdges;
	for (int i = 0; i < 4; i++) {
		bsptest::PutVec3(vertices, size_t(i) * 12, corners[i]);
		bsptest::PutU16(edges, size_t(i) * 4, uint16_t(i));
		bsptest::PutU16(edges, size_t(i) * 4 + 2, uint16_t((i + 1) % 4));
		bsptest::PutI32(surfEdges, size_t(i) * 4, i);
	}
	map.SetLump(bsptest::kVertices, vertices);
	map.SetLump(bsptest::kEdges, edges);
	map.SetLump(bsptest::kSurfEdges, surfEdges);
	Bytes faces, dispInfos, dispVerts(size_t(dispCount) * 25 * 20, 0);
	for (int i = 0; i < dispCount; i++) {
		bsptest::PutU16(faces, size_t(i) * 56 + 8, 4);  // numedges
		bsptest::PutU16(faces, size_t(i) * 56 + 12, uint16_t(i));  // dispinfo
		faces.resize(size_t(i + 1) * 56, 0);
		bsptest::PutVec3(dispInfos, size_t(i) * 176, startPosition.value_or(corners[0]));
		bsptest::PutI32(dispInfos, size_t(i) * 176 + 20, 2);  // power
		bsptest::PutI32(dispInfos, size_t(i) * 176 + 32, 1);  // CONTENTS_SOLID
		dispInfos.resize(size_t(i + 1) * 176, 0);
		bsptest::PutVec3(dispVerts, size_t(i) * 25 * 20, {0, 0, 1});
		bsptest::PutF32(dispVerts, size_t(i) * 25 * 20 + 12, lift);
	}
	map.SetLump(bsptest::kFaces, faces);
	map.SetLump(bsptest::kDispInfo, dispInfos);
	map.SetLump(bsptest::kDispVerts, dispVerts);
	return map.Build();
}

// The world's build error, "built" when it builds.
std::string BuildError(const Bytes &bytes) {
	Result<BspFile> parsed = BspFile::Parse(bytes);
	if (!parsed) {
		return "parse: " + parsed.error;
	}
	Result<director::bsp::BspWorld> world = director::bsp::BspWorld::Build(*parsed.value);
	return world ? "built" : world.error;
}

// A Valve LZMA lump header ("LZMA", the sizes, the properties lc 3, lp 0,
// pb 2 and a 64 KB dictionary) in front of the stream.
Bytes ValveLzma(uint32_t actualSize, const Bytes &stream) {
	Bytes lump(17, 0);
	std::memcpy(lump.data(), "LZMA", 4);
	bsptest::PutI32(lump, 4, int32_t(actualSize));
	bsptest::PutI32(lump, 8, int32_t(stream.size()));
	lump[12] = 0x5d;
	bsptest::PutI32(lump, 13, 1 << 16);
	lump.insert(lump.end(), stream.begin(), stream.end());
	return lump;
}

std::string Decompress(const Bytes &lump, size_t maxSize) {
	std::vector<uint8_t> output;
	return director::bsp::DecompressValveLzma(lump.data(), lump.size(), maxSize, output);
}

// A file of the bytes in the temporary directory, removed with the object.
class TemporaryFile {
public:
	TemporaryFile(const std::string &name, const Bytes &bytes)
	    : path_((std::filesystem::temp_directory_path() / ("director-tests-" + name)).string()) {
		std::ofstream file(path_, std::ios::binary);
		file.write(reinterpret_cast<const char *>(bytes.data()), std::streamsize(bytes.size()));
	}
	~TemporaryFile() { std::remove(path_.c_str()); }
	const std::string &Path() const { return path_; }

private:
	std::string path_;
};

// A VPK version 1 directory file: one entry "models/a.mdl" whose data lies
// in the directory file after the tree, `length` bytes at `offset`.
Bytes VpkDirectory(uint32_t offset, uint32_t length, bool isTerminated = true) {
	Bytes tree;
	for (const char *text : {"mdl", "models", "a"}) {
		tree.insert(tree.end(), text, text + std::strlen(text) + 1);
	}
	Bytes entry(18, 0);
	bsptest::PutU16(entry, 6, 0x7fff);
	bsptest::PutI32(entry, 8, int32_t(offset));
	bsptest::PutI32(entry, 12, int32_t(length));
	bsptest::PutU16(entry, 16, isTerminated ? 0xffff : 0);
	tree.insert(tree.end(), entry.begin(), entry.end());
	tree.insert(tree.end(), {0, 0, 0});
	Bytes file(12, 0);
	bsptest::PutI32(file, 0, 0x55aa1234);
	bsptest::PutI32(file, 4, 1);
	bsptest::PutI32(file, 8, int32_t(tree.size()));
	file.insert(file.end(), tree.begin(), tree.end());
	file.insert(file.end(), {'I', 'D', 'S', 'T'});
	return file;
}

// A static prop lump of version 10: the names, no leaves, then `propCount`
// records of 76 bytes naming model `model`.
director::bsp::GameLump StaticPropLump(int32_t nameCount, int32_t propCount, uint16_t model) {
	director::bsp::GameLump lump;
	lump.version = 10;
	Bytes &bytes = lump.bytes;
	bsptest::PutI32(bytes, 0, nameCount);
	bytes.resize(4 + 128 * size_t(std::max(nameCount, 0)), 0);
	size_t at = bytes.size();
	bsptest::PutI32(bytes, at, 0);
	bsptest::PutI32(bytes, at + 4, propCount);
	for (int32_t i = 0; i < propCount; i++) {
		bsptest::PutU16(bytes, at + 8 + 76 * size_t(i) + 24, model);
		bytes.resize(at + 8 + 76 * size_t(i + 1), 0);
	}
	return lump;
}

}  // namespace

TEST(BspMalformedHeadersAndLumpsAreErrors) {
	CHECK(ParseError(bsptest::MinimalMap().Build()) == "parsed");
	Bytes truncated = bsptest::MinimalMap().Build();
	truncated.resize(100);
	CHECK(Contains(ParseError(truncated), "no VBSP header"));

	bsptest::BspBuilder pastTheEnd = bsptest::MinimalMap();
	pastTheEnd.OverrideLength(bsptest::kPlanes, 1 << 30);
	CHECK(Contains(ParseError(pastTheEnd.Build()), "lump 1 extends past the end of the file"));

	// More planes than limits::kPlanes: refused by the lump's size.
	bsptest::BspBuilder tooMany = bsptest::MinimalMap();
	tooMany.SetLump(bsptest::kPlanes, Bytes(20 * (director::bsp::limits::kPlanes + 1), 0));
	CHECK(Contains(ParseError(tooMany.Build()), "lump 1 holds"));

	// A compressed lump whose directory claims more than its limit is refused
	// before anything is decompressed.
	bsptest::BspBuilder oversize = bsptest::MinimalMap();
	oversize.SetLump(bsptest::kPlanes, ValveLzma(0x7fffffff, Bytes(8, 0)), 0, 0x7fffffff);
	CHECK(Contains(ParseError(oversize.Build()), "more than the"));

	// An LZMA header that claims more than the directory says.
	bsptest::BspBuilder claimsMore = bsptest::MinimalMap();
	claimsMore.SetLump(bsptest::kPlanes, ValveLzma(4096, Bytes(8, 0)), 0, 20);
	CHECK(Contains(ParseError(claimsMore.Build()), "claims 4096 decompressed bytes"));
}

TEST(BspGameLumpsOutOfRangeAreErrors) {
	// Flagged compressed, its data no LZMA, its length far past the file (the
	// copy of that length once read past the buffer).
	bsptest::GameLumpSpec compressed;
	compressed.flags = 1;
	compressed.data = {'N', 'O', 'T', 'L', 'Z', 'M', 'A', '!'};
	compressed.length = 0x10000000;
	bsptest::BspBuilder notLzma = bsptest::MinimalMap();
	notLzma.SetGameLumps({compressed});
	CHECK(Contains(ParseError(notLzma.Build()), "game lump 0 is flagged compressed but holds no LZMA data"));

	bsptest::GameLumpSpec tooLong;
	tooLong.data = Bytes(8, 0);
	tooLong.length = 0x10000000;
	bsptest::BspBuilder pastTheEnd = bsptest::MinimalMap();
	pastTheEnd.SetGameLumps({tooLong});
	CHECK(Contains(ParseError(pastTheEnd.Build()), "game lump 0 extends past the end of the file"));

	bsptest::GameLumpSpec large;
	large.flags = 1;
	large.length = 0x10000000;
	large.data = ValveLzma(0x10000000, Bytes(8, 0));
	bsptest::BspBuilder tooLarge = bsptest::MinimalMap();
	tooLarge.SetGameLumps({large});
	CHECK(Contains(ParseError(tooLarge.Build()), "game lump 0 holds 268435456 bytes, more than the 67108864"));

	bsptest::GameLumpSpec stored;
	stored.data = Bytes(8, 7);
	bsptest::BspBuilder fine = bsptest::MinimalMap();
	fine.SetGameLumps({stored});
	Result<BspFile> parsed = BspFile::Parse(fine.Build());
	REQUIRE(parsed);
	CHECK(parsed.value->staticProps.bytes == Bytes(8, 7));
}

TEST(BspNodeTreesThatAreNoTreesAreErrors) {
	// A chain deeper than limits::kTreeDepth once overflowed the stack.
	CHECK(ParseError(ChainMap(int(director::bsp::limits::kTreeDepth), false)) == "parsed");
	CHECK(Contains(ParseError(ChainMap(int(director::bsp::limits::kTreeDepth) + 1, false)), "deeper than 1024"));
	// Two children that are one node: a trace's cost doubled per node.
	CHECK(Contains(ParseError(ChainMap(40, true)), "node 1 has more than one parent"));

	bsptest::BspBuilder orphan = bsptest::MinimalMap();
	orphan.SetLump(bsptest::kNodes, bsptest::NodeLump({{0, -2, -1}, {0, -2, -1}}));
	CHECK(Contains(ParseError(orphan.Build()), "node 1 is neither a model's head node nor any node's child"));

	// A second model whose head node is the world's child.
	bsptest::BspBuilder sharedHead = bsptest::MinimalMap();
	sharedHead.SetLump(bsptest::kNodes, bsptest::NodeLump({{0, 1, -1}, {0, -2, -1}}));
	sharedHead.SetLump(bsptest::kModels, bsptest::ModelLump({0, 1}));
	CHECK(Contains(ParseError(sharedHead.Build()), "node 1 is a model's head node and a child of another node"));

	bsptest::BspBuilder missingHead = bsptest::MinimalMap();
	missingHead.SetLump(bsptest::kModels, bsptest::ModelLump({0, 5}));
	CHECK(Contains(ParseError(missingHead.Build()), "model 1's head node 5 is missing"));

	// A brush entity's tree after the world's is fine, and the world walks
	// its own tree.
	bsptest::BspBuilder twoModels = bsptest::MinimalMap();
	twoModels.SetLump(bsptest::kNodes, bsptest::NodeLump({{0, -2, -1}, {0, -2, -1}}));
	twoModels.SetLump(bsptest::kModels, bsptest::ModelLump({0, 1}));
	Result<BspFile> parsed = BspFile::Parse(twoModels.Build());
	REQUIRE(parsed);
	Result<director::bsp::BspWorld> world = director::bsp::BspWorld::Build(*parsed.value);
	REQUIRE(world);
	director::Trace trace = world.value->TraceRay({10, 0, 0}, {-10, 0, 0}, director::Mask::SolidBrushOnly);
	CHECK(trace.fraction == 1.0f);  // leaf 0 holds no brush
	CHECK(world.value->PointOutsideWorld({-10, 0, 0}));
	CHECK(!world.value->PointOutsideWorld({10, 0, 0}));
}

TEST(BspLeafBrushesMustExistWhereTheWorldTracesThem) {
	// The world's tree (leaves 1 and 0) and a brush entity's (leaves 2 and 0);
	// the one leaf brush names brush 0 of a map without brushes.
	auto withBrushListedBy = [](size_t leaf) {
		bsptest::BspBuilder map = bsptest::MinimalMap();
		map.SetLump(bsptest::kNodes, bsptest::NodeLump({{0, -2, -1}, {0, -3, -1}}));
		map.SetLump(bsptest::kModels, bsptest::ModelLump({0, 1}));
		Bytes leaves = bsptest::LeafLump({1, 0, 1});
		bsptest::PutU16(leaves, leaf * 32 + 26, 1);
		map.SetLump(bsptest::kLeaves, leaves, 1);
		map.SetLump(bsptest::kLeafBrushes, Bytes(2, 0));
		return map.Build();
	};
	CHECK(Contains(ParseError(withBrushListedBy(1)), "leaf 1 lists the missing brush 0"));
	// As in the engine, which reads a leaf's brushes only when it traces the
	// leaf's model (mge_ammomod's last brush model lists 16 missing brushes).
	Result<BspFile> parsed = BspFile::Parse(withBrushListedBy(2));
	REQUIRE(parsed);
	Result<director::bsp::BspWorld> world = director::bsp::BspWorld::Build(*parsed.value);
	REQUIRE(world);
	director::Trace trace = world.value->TraceHull({10, 0, 0}, {-10, 0, 0}, {-4, -4, -4}, {4, 4, 4},
	                                               director::Mask::SolidBrushOnly);
	CHECK(trace.fraction == 1.0f);
}

TEST(BspPlaneTypesMustMatchTheirNormals) {
	auto withPlane = [](bsptest::PlaneRecord plane) {
		bsptest::BspBuilder map = bsptest::MinimalMap();
		map.SetLump(bsptest::kPlanes, bsptest::PlaneLump({{{1, 0, 0}, 0.0f, 0}, plane}));
		return ParseError(map.Build());
	};
	CHECK(withPlane({{0, 0, -1}, 4.0f, 2}) == "parsed");
	CHECK(withPlane({{0.6f, 0.8f, 0}, 4.0f, 4}) == "parsed");
	CHECK(Contains(withPlane({{0, 0, 1}, 4.0f, 6}), "plane 1 has the unknown type 6"));
	CHECK(Contains(withPlane({{0, 0, 1}, 4.0f, -7}), "plane 1 has the unknown type -7"));
	CHECK(Contains(withPlane({{0.6f, 0.8f, 0}, 4.0f, 0}), "of axial type 0 but its normal is not that axis"));

	bsptest::BspBuilder backwards = bsptest::MinimalMap();
	backwards.SetLump(bsptest::kPlanes, bsptest::PlaneLump({{{-1, 0, 0}, 0.0f, 0}}));
	CHECK(Contains(ParseError(backwards.Build()), "node 0's axial plane faces against its axis"));
}

TEST(BspDisplacementsNeedNoTriangleTags) {
	// One displacement of power 2 on a square face, and no disp tris lump.
	bsptest::BspBuilder map = bsptest::MinimalMap();
	Bytes vertices;
	const director::Vec3 corners[4] = {{0, 0, 0}, {0, 64, 0}, {64, 64, 0}, {64, 0, 0}};
	for (int i = 0; i < 4; i++) bsptest::PutVec3(vertices, size_t(i) * 12, corners[i]);
	map.SetLump(bsptest::kVertices, vertices);
	Bytes edges, surfEdges;
	for (int i = 0; i < 4; i++) {
		bsptest::PutU16(edges, size_t(i) * 4, uint16_t(i));
		bsptest::PutU16(edges, size_t(i) * 4 + 2, uint16_t((i + 1) % 4));
		bsptest::PutI32(surfEdges, size_t(i) * 4, i);
	}
	map.SetLump(bsptest::kEdges, edges);
	map.SetLump(bsptest::kSurfEdges, surfEdges);
	Bytes face(56, 0);
	bsptest::PutI32(face, 4, 0);  // firstedge
	bsptest::PutU16(face, 8, 4);  // numedges
	bsptest::PutU16(face, 12, 0);  // dispinfo
	map.SetLump(bsptest::kFaces, face);
	Bytes dispInfo(176, 0);
	bsptest::PutI32(dispInfo, 20, 2);  // power
	bsptest::PutI32(dispInfo, 32, 1);  // CONTENTS_SOLID
	map.SetLump(bsptest::kDispInfo, dispInfo);
	map.SetLump(bsptest::kDispVerts, Bytes(25 * 20, 0));
	Result<BspFile> parsed = BspFile::Parse(map.Build());
	REQUIRE(parsed);
	Result<director::bsp::BspWorld> world = director::bsp::BspWorld::Build(*parsed.value);
	REQUIRE(world);
	CHECK(world.value->DisplacementCount() == 1);
	director::Trace trace = world.value->TraceRay({32, 32, 50}, {32, 32, -50}, director::Mask::SolidBrushOnly);
	CHECK(trace.hit);
	CHECK_NEAR(trace.end.z, 0.0, 0.1);
}

TEST(BspDisplacementsBeyondTheWorldAreErrors) {
	// One displacement at +-1e6 over 256 leaves was listed in each of them;
	// thousands of them took gigabytes.
	CHECK(BuildError(DisplacementMap(255, 1, 1000.0f)) == "built");
	CHECK(Contains(ParseError(DisplacementMap(255, 1, 1e6f)), "displacement 0 reaches beyond the world's coordinates"));
	// A start position far out or not a number.
	director::Vec3 farStart{1000.0f, 1000.0f, 1e6f};
	CHECK(Contains(ParseError(DisplacementMap(255, 1, 1000.0f, 0.0f, farStart)), "displacement 0 reaches"));
	director::Vec3 nanStart{NAN, 0.0f, 0.0f};
	CHECK(Contains(ParseError(DisplacementMap(255, 1, 1000.0f, 0.0f, nanStart)), "displacement 0 reaches"));
	// A surface pushed out of the world by a vertex: its corners stay in.
	CHECK(BuildError(DisplacementMap(255, 1, 1000.0f, 2 * 16384.0f)) == "built");
	CHECK(Contains(ParseError(DisplacementMap(255, 1, 1000.0f, 2 * 16384.0f + 64.0f)), "displacement 0 reaches"));
	CHECK(Contains(ParseError(DisplacementMap(255, 1, 1000.0f, INFINITY)), "displacement 0 reaches"));
}

TEST(BspDisplacementLeafListsAreBounded) {
	// Displacements across a world of 4096 leaves, each in all of them: 255
	// fill the lists to 1044480 entries, 257 would pass limits::kDispLeafEntries.
	static_assert(director::bsp::limits::kDispLeafEntries == 1048576, "the counts below assume the limit");
	CHECK(BuildError(DisplacementMap(4095, 255, 16000.0f)) == "built");
	CHECK(Contains(BuildError(DisplacementMap(4095, 257, 16000.0f)),
	               "the displacements reach into more than 1048576 leaves together"));
}

TEST(LzmaMalformedStreamsAreErrors) {
	Bytes zeros(64, 0);
	CHECK(Contains(Decompress(ValveLzma(16, {1, 0, 0, 0, 0}), 16), "does not start with a zero byte"));
	// The first bits decode as a match, which can only reach before the start.
	Bytes match = {0, 0x90, 0, 0, 0};
	match.insert(match.end(), zeros.begin(), zeros.end());
	CHECK(Contains(Decompress(ValveLzma(16, match), 16), "reaches before the start of the output"));
	// A rep match before any output.
	Bytes rep = {0, 0xff, 0xff, 0xff, 0xfe};
	rep.insert(rep.end(), zeros.begin(), zeros.end());
	CHECK(Contains(Decompress(ValveLzma(16, rep), 16), "a repeated match before any output"));
	CHECK(Contains(Decompress(ValveLzma(16, {0, 0, 0}), 16), "ends early"));
	CHECK(Contains(Decompress(ValveLzma(1 << 20, zeros), 1 << 10), "claims 1048576 decompressed bytes"));
	Bytes lying = ValveLzma(16, zeros);
	bsptest::PutI32(lying, 8, 1 << 20);
	CHECK(Contains(Decompress(lying, 16), "claims 1048576 compressed bytes"));
}

TEST(PakFileEntriesOutOfRangeAreErrors) {
	Bytes zip = bsptest::StoredZip({{"models/a.mdl", Bytes(40, 1)}});
	Result<director::bsp::PakFile> good = director::bsp::PakFile::Parse(zip);
	REQUIRE(good);
	CHECK(good.value->Read("models/a.mdl") == Bytes(40, 1));

	// The central directory's compressed size runs past the lump.
	Bytes pastTheLump = zip;
	size_t directory = 30 + 12 + 40;
	bsptest::PutI32(pastTheLump, directory + 20, -16);
	Result<director::bsp::PakFile> broken = director::bsp::PakFile::Parse(pastTheLump);
	CHECK(!broken);
	CHECK(Contains(broken.error, "pakfile entry models/a.mdl runs past the lump"));

	Bytes localPastTheLump = zip;
	bsptest::PutI32(localPastTheLump, directory + 42, -8);
	CHECK(Contains(director::bsp::PakFile::Parse(localPastTheLump).error, "pakfile entry 0 is broken"));

	Bytes truncated(zip.begin(), zip.begin() + 50);
	CHECK(Contains(director::bsp::PakFile::Parse(truncated).error, "no zip directory"));
}

TEST(VpkBrokenDirectoriesAreErrors) {
	TemporaryFile good("good_dir.vpk", VpkDirectory(0, 4));
	Result<director::bsp::VpkArchive> archive = director::bsp::VpkArchive::Open(good.Path());
	REQUIRE(archive);
	std::optional<Bytes> model = archive.value->Read("models/a.mdl");
	REQUIRE(model);
	CHECK(*model == Bytes({'I', 'D', 'S', 'T'}));

	// An entry whose data lies past the file reads as nothing, and nothing of
	// its claimed size is allocated.
	TemporaryFile pastTheFile("past_dir.vpk", VpkDirectory(0xfffffff0u, 0xfffffff0u));
	Result<director::bsp::VpkArchive> past = director::bsp::VpkArchive::Open(pastTheFile.Path());
	REQUIRE(past);
	CHECK(!past.value->Read("models/a.mdl"));

	TemporaryFile unterminated("unterminated_dir.vpk", VpkDirectory(0, 4, false));
	CHECK(Contains(director::bsp::VpkArchive::Open(unterminated.Path()).error, "broken directory tree"));

	Bytes cut = VpkDirectory(0, 4);
	bsptest::PutI32(cut, 8, 1 << 20);
	TemporaryFile treePastTheFile("cut_dir.vpk", cut);
	CHECK(Contains(director::bsp::VpkArchive::Open(treePastTheFile.Path()).error, "the tree runs past the file"));

	Bytes signature = VpkDirectory(0, 4);
	signature[0] = 0;
	TemporaryFile noVpk("novpk_dir.vpk", signature);
	CHECK(Contains(director::bsp::VpkArchive::Open(noVpk.Path()).error, "not a VPK directory file"));
}

TEST(StaticPropLumpsOutOfRangeAreErrors) {
	Result<std::vector<director::bsp::StaticProp>> good = director::bsp::ParseStaticProps(StaticPropLump(1, 2, 0));
	REQUIRE(good);
	CHECK(good.value->size() == 2);
	CHECK(Contains(director::bsp::ParseStaticProps(StaticPropLump(1, 2, 3)).error, "names the missing model 3"));

	director::bsp::GameLump names = StaticPropLump(1, 1, 0);
	bsptest::PutI32(names.bytes, 0, 0x7fffffff);
	CHECK(Contains(director::bsp::ParseStaticProps(names).error, "the static prop dictionary runs past the lump"));
	director::bsp::GameLump leaves = StaticPropLump(1, 1, 0);
	bsptest::PutI32(leaves.bytes, 4 + 128, 0x7fffffff);
	CHECK(Contains(director::bsp::ParseStaticProps(leaves).error, "the static prop leaves run past the lump"));
	director::bsp::GameLump props = StaticPropLump(1, 1, 0);
	bsptest::PutI32(props.bytes, 4 + 128 + 4, 7);
	CHECK(Contains(director::bsp::ParseStaticProps(props).error, "bytes do not hold 7 static props"));
}

TEST(EntityLumpsThatDoNotParseAreErrors) {
	CHECK(director::bsp::ParseEntities("{ \"classname\" \"worldspawn\" }"));
	CHECK(Contains(director::bsp::ParseEntities("\"classname\" \"worldspawn\"").error, "does not start with {"));
	CHECK(Contains(director::bsp::ParseEntities("{ \"classname\"").error, "has a broken key or value"));
	CHECK(Contains(director::bsp::ParseEntities("{ \"classname\" { }").error, "has a broken key or value"));
}

TEST(CollisionModelLedgeTreesThatAreNoTreesAreErrors) {
	// A root with two leaves: one ledge, read twice.
	Result<director::bsp::CollisionModel> good = director::bsp::ParseCollisionModel(
	    bsptest::CollisionModelFile({56, 0, 0}, 4));
	REQUIRE(good);
	CHECK(good.value->pieces.size() == 2);

	// Nodes whose right child is their left one: 2^39 ledges from 40 nodes.
	std::vector<int32_t> dag(40, 28);
	dag.back() = 0;
	CHECK(Contains(director::bsp::ParseCollisionModel(bsptest::CollisionModelFile(dag, 4)).error, "twice"));
	CHECK(Contains(director::bsp::ParseCollisionModel(bsptest::CollisionModelFile({-28, 0}, 4)).error,
	               "right child lies before it"));
	CHECK(Contains(director::bsp::ParseCollisionModel(bsptest::CollisionModelFile({0}, 2049)).error,
	               "2049 triangles, more than the 2048"));
	// Five leaves of 2000 triangles each: more than 8192 in the model.
	CHECK(Contains(director::bsp::ParseCollisionModel(
	                   bsptest::CollisionModelFile({56, 0, 56, 0, 56, 0, 56, 0, 0}, 2000))
	                   .error,
	               "more than 8192 triangles"));
}

TEST(GameFilesStayInTheGameDirectories) {
	Bytes zip = bsptest::StoredZip({{"models/a.mdl", Bytes(8, 1)}});
	Result<director::bsp::PakFile> pak = director::bsp::PakFile::Parse(zip);
	REQUIRE(pak);
	std::filesystem::path root = std::filesystem::temp_directory_path() / "director-tests-gamefiles";
	std::filesystem::create_directories(root / "tf");
	std::ofstream(root / "secret.mdl") << "outside";
	director::bsp::GameFiles files((root / "tf").string(), std::move(pak.value));
	CHECK(files.Read("models/a.mdl"));
	CHECK(!files.Read("../secret.mdl"));
	CHECK(!files.Read("models/../../secret.mdl"));
	CHECK(!files.Read((root / "secret.mdl").string()));
	CHECK(!files.Read(std::string("models/a.mdl\0x", 14)));
	CHECK(!files.Read(""));
	std::filesystem::remove_all(root);
}

TEST(GameFilesFindHl2NextToTheGameDirectory) {
	// A map's default game directory is "<map directory>/.."; hl2/ is next to
	// the tf directory it names, not in tf/maps/.
	std::filesystem::path root = std::filesystem::temp_directory_path() / "director-tests-hl2";
	std::filesystem::create_directories(root / "tf" / "maps");
	std::filesystem::create_directories(root / "hl2" / "models");
	std::ofstream(root / "hl2" / "models" / "b.mdl") << "hl2";
	for (const std::filesystem::path &vpk : {root / "tf" / "tf2_misc_dir.vpk", root / "hl2" / "hl2_misc_dir.vpk"}) {
		Bytes directory = VpkDirectory(0, 4);
		std::ofstream(vpk, std::ios::binary).write(reinterpret_cast<const char *>(directory.data()),
		                                           std::streamsize(directory.size()));
	}
	for (const std::string &gameDirectory :
	     {(root / "tf").string(), (root / "tf").string() + "/", (root / "tf" / "maps" / "..").string()}) {
		director::bsp::GameFiles files(gameDirectory, nullptr);
		CHECK(files.ArchiveCount() == 2);
		CHECK(files.Read("models/b.mdl"));
	}
	std::filesystem::remove_all(root);
}

TEST(MapFilesAreFoundByPlainNamesOnly) {
	// A map's name comes from a timeline or a demo: "../outside" once loaded
	// the map next to the map directory.
	std::filesystem::path root = std::filesystem::temp_directory_path() / "director-tests-mapnames";
	std::filesystem::create_directories(root / "maps" / "sub");
	for (const std::filesystem::path &path :
	     {root / "outside.bsp", root / "maps" / "a.bsp", root / "maps" / "sub" / "b.bsp"}) {
		std::ofstream(path) << "VBSP";
	}
	std::vector<std::string> directories = {(root / "maps").string()};
	Result<std::string> found = director::bsp::FindMapFile("a", directories);
	REQUIRE(found);
	CHECK(*found.value == (root / "maps" / "a.bsp").string());
	for (const std::string &name : {std::string("../outside"), std::string("sub/b"), std::string("sub\\b"),
	                                std::string(".."), std::string("."), std::string(), std::string("a\0x", 3)}) {
		CHECK(Contains(director::bsp::FindMapFile(name, directories).error, "is no plain file name"));
	}
	CHECK(Contains(director::bsp::FindMapFile("c", directories).error, "map c is in none of the map directories"));
	std::filesystem::remove_all(root);
}
