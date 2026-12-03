// Copyright 2026 ETF2L Contributors, Dave
#include "director/bsp/prop_model.h"

#include <algorithm>
#include <cfloat>
#include <cstring>
#include <unordered_map>
#include <unordered_set>

namespace director::bsp {

namespace {

constexpr size_t kStudioHullOffset = 104;  // studiohdr_t::hull_min
constexpr size_t kStudioHeaderMinSize = 128;
constexpr int kStudioMinVersion = 44;
constexpr int kStudioMaxVersion = 49;

constexpr size_t kSurfaceHeaderSize = 28;   // compactsurfaceheader_t
constexpr size_t kCompactSurfaceSize = 48;  // IVP_Compact_Surface
constexpr size_t kLedgetreeRootOffset = 32;  // IVP_Compact_Surface::offset_ledgetree_root
constexpr size_t kLedgeNodeSize = 28;       // IVP_Compact_Ledgetree_Node
constexpr size_t kLedgeSize = 16;           // IVP_Compact_Ledge
constexpr size_t kTriangleSize = 16;        // IVP_Compact_Triangle
constexpr size_t kPointSize = 16;           // IVP_Compact_Poly_Point
constexpr size_t kMaxTreeDepth = 256;
// The most a collision model may hold. Over the 6709 .phy files of
// tf2_misc_dir.vpk and hl2_misc_dir.vpk the largest have 182 ledges and 2256
// triangles (models/props_halloween/hwn_kart_track04.phy), the largest
// ledge 802 triangles (models/props_vehicles/train_tankcar.phy) and the
// deepest ledge tree 9 levels; every tree is a tree, its right offsets
// positive.
constexpr size_t kMaxPieces = 1024;
constexpr int kMaxLedgeTriangles = 2048;
constexpr size_t kMaxModelTriangles = 8192;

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

// A byte range of the file that every read is checked against.
struct Span {
	const uint8_t *data;
	size_t size;

	bool Holds(int64_t offset, size_t count) const {
		return offset >= 0 && uint64_t(offset) <= size && count <= size - size_t(offset);
	}
};

// The leaves of a compact surface's ledge tree: the convex ledges. A node's
// left child follows it, its right child lies at its offset_right_node,
// further on; a node without a right child is a leaf. The walk makes sure it
// is a tree, each node reached once, so the ledges it yields are as many as
// the surface holds nodes, and caps them and their triangles.
class SurfaceReader {
public:
	explicit SurfaceReader(Span surface) : surface_(surface) {}

	std::string Read(CollisionModel &model) {
		if (!surface_.Holds(0, kCompactSurfaceSize)) {
			return "the compact surface is cut off";
		}
		int64_t root = ReadI32(surface_.data + kLedgetreeRootOffset);
		std::vector<std::pair<int64_t, size_t>> pending{{root, 0}};
		std::unordered_set<int64_t> visited;
		while (!pending.empty()) {
			auto [node, depth] = pending.back();
			pending.pop_back();
			if (!surface_.Holds(node, kLedgeNodeSize)) {
				return "a ledge tree node lies outside the surface";
			}
			if (depth > kMaxTreeDepth) {
				return "the ledge tree is deeper than " + std::to_string(kMaxTreeDepth);
			}
			if (!visited.insert(node).second) {
				return "the ledge tree reaches node " + std::to_string(node) + " twice";
			}
			const uint8_t *data = surface_.data + node;
			int32_t rightOffset = ReadI32(data);
			if (rightOffset < 0) {
				return "a ledge tree node's right child lies before it";
			}
			if (rightOffset != 0) {
				pending.push_back({node + rightOffset, depth + 1});
				pending.push_back({node + int64_t(kLedgeNodeSize), depth + 1});
				continue;
			}
			std::string error = ReadLedge(node + ReadI32(data + 4), model);
			if (!error.empty()) {
				return error;
			}
		}
		return "";
	}

private:
	std::string ReadLedge(int64_t ledge, CollisionModel &model) {
		if (!surface_.Holds(ledge, kLedgeSize)) {
			return "a ledge lies outside the surface";
		}
		const uint8_t *data = surface_.data + ledge;
		int64_t points = ledge + ReadI32(data);
		int triangleCount = int16_t(data[12] | (data[13] << 8));
		if (triangleCount <= 0 || !surface_.Holds(ledge + int64_t(kLedgeSize), size_t(triangleCount) * kTriangleSize)) {
			return "a ledge's triangles lie outside the surface";
		}
		if (triangleCount > kMaxLedgeTriangles) {
			return "a ledge has " + std::to_string(triangleCount) + " triangles, more than the " +
			       std::to_string(kMaxLedgeTriangles) + " one may";
		}
		if (model.pieces.size() >= kMaxPieces) {
			return "the collision model has more than " + std::to_string(kMaxPieces) + " ledges";
		}
		triangleTotal_ += size_t(triangleCount);
		if (triangleTotal_ > kMaxModelTriangles) {
			return "the collision model has more than " + std::to_string(kMaxModelTriangles) + " triangles";
		}
		ConvexPiece piece;
		std::unordered_map<uint32_t, uint16_t> vertexOfPoint;
		for (int i = 0; i < triangleCount; i++) {
			const uint8_t *triangle = data + kLedgeSize + size_t(i) * kTriangleSize;
			std::array<uint16_t, 3> corners{};
			for (int edge = 0; edge < 3; edge++) {
				uint32_t point = uint32_t(ReadI32(triangle + 4 + edge * 4)) & 0xffff;
				auto found = vertexOfPoint.find(point);
				if (found == vertexOfPoint.end()) {
					int64_t at = points + int64_t(point) * int64_t(kPointSize);
					if (!surface_.Holds(at, kPointSize)) {
						return "a ledge's point lies outside the surface";
					}
					Vec3 ivp = ReadVec3(surface_.data + at);
					found = vertexOfPoint.emplace(point, uint16_t(piece.vertices.size())).first;
					piece.vertices.push_back(IvpToHammer(ivp.x, ivp.y, ivp.z));
				}
				corners[edge] = found->second;
			}
			piece.triangles.push_back(corners);
		}
		for (Vec3 vertex : piece.vertices) {
			for (int axis = 0; axis < 3; axis++) {
				model.mins[axis] = std::min(model.mins[axis], vertex[axis]);
				model.maxs[axis] = std::max(model.maxs[axis], vertex[axis]);
			}
		}
		model.pieces.push_back(std::move(piece));
		return "";
	}

	Span surface_;
	size_t triangleTotal_ = 0;
};

}  // namespace

Result<ModelHull> ParseModelHull(const std::vector<uint8_t> &bytes) {
	if (bytes.size() < kStudioHeaderMinSize || std::memcmp(bytes.data(), "IDST", 4) != 0) {
		return {nullptr, "not a studio model (no IDST header)"};
	}
	int version = ReadI32(bytes.data() + 4);
	if (version < kStudioMinVersion || version > kStudioMaxVersion) {
		return {nullptr, "studio model version " + std::to_string(version) + ", only 44 to 49 are read"};
	}
	auto hull = std::make_unique<ModelHull>();
	hull->mins = ReadVec3(bytes.data() + kStudioHullOffset);
	hull->maxs = ReadVec3(bytes.data() + kStudioHullOffset + 12);
	return {std::move(hull), ""};
}

Result<CollisionModel> ParseCollisionModel(const std::vector<uint8_t> &bytes) {
	Span file{bytes.data(), bytes.size()};
	if (!file.Holds(0, 16)) {
		return {nullptr, "the collision model has no header"};
	}
	int32_t headerSize = ReadI32(bytes.data());
	int32_t solidCount = ReadI32(bytes.data() + 8);
	if (solidCount < 1) {
		return {nullptr, "the collision model has no solid"};
	}
	if (!file.Holds(headerSize, 4)) {
		return {nullptr, "the collision model's first solid is cut off"};
	}
	int32_t solidSize = ReadI32(bytes.data() + headerSize);
	int64_t solidStart = int64_t(headerSize) + 4;
	if (solidSize < 0 || !file.Holds(solidStart, size_t(solidSize))) {
		return {nullptr, "the collision model's first solid is cut off"};
	}
	Span solid{bytes.data() + solidStart, size_t(solidSize)};
	bool hasVphysicsHeader = solid.Holds(0, kSurfaceHeaderSize) && std::memcmp(solid.data, "VPHY", 4) == 0;
	if (hasVphysicsHeader && (solid.data[6] | (solid.data[7] << 8)) != 0) {
		return {nullptr, "the collision model is not an IVP compact surface"};
	}
	size_t surfaceOffset = hasVphysicsHeader ? kSurfaceHeaderSize : 0;
	Span surface{solid.data + surfaceOffset, solid.size - std::min(solid.size, surfaceOffset)};
	if (!surface.Holds(0, kCompactSurfaceSize) || std::memcmp(surface.data + 44, "IVPS", 4) != 0) {
		return {nullptr, "the collision model's surface has no IVPS id"};
	}
	auto model = std::make_unique<CollisionModel>();
	model->mins = {FLT_MAX, FLT_MAX, FLT_MAX};
	model->maxs = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
	std::string error = SurfaceReader(surface).Read(*model);
	if (!error.empty()) {
		return {nullptr, error};
	}
	if (model->pieces.empty()) {
		return {nullptr, "the collision model has no convex pieces"};
	}
	return {std::move(model), ""};
}

}  // namespace director::bsp
