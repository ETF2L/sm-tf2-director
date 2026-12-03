// Copyright 2026 ETF2L Contributors, Dave
#include "director/bsp/prop_collision.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>

#include "director/bsp/prop_model.h"

namespace director::bsp {

namespace {

using detail::TraceResult;

constexpr size_t kLeafPieces = 4;
constexpr size_t kMaxDepth = 128;
// Slack around the hierarchy's boxes, wider than any plane epsilon.
constexpr float kBoxSlack = 1.0f;
// Triangles closer to coplanar than this give one plane.
constexpr float kSameNormal = 0.99999f;
constexpr float kSameDist = 0.01f;
constexpr double kMinNormalLength = 1e-6;
// How far past perpendicular to every face normal a direction may lead and
// still count as leading out of a piece (NormalsBoundAVolume).
constexpr double kConeTolerance = 1e-6;

float DotProductAbs(Vec3 a, Vec3 b) { return std::fabs(a.x * b.x) + std::fabs(a.y * b.y) + std::fabs(a.z * b.z); }

// AngleMatrix of the SDK's mathlib (QAngle pitch, yaw, roll): the rotation
// a prop's model space has in the world.
void AngleMatrix(Vec3 angles, float matrix[3][3]) {
	float sy = std::sin(DegToRad(angles.y)), cy = std::cos(DegToRad(angles.y));
	float sp = std::sin(DegToRad(angles.x)), cp = std::cos(DegToRad(angles.x));
	float sr = std::sin(DegToRad(angles.z)), cr = std::cos(DegToRad(angles.z));
	matrix[0][0] = cp * cy;
	matrix[1][0] = cp * sy;
	matrix[2][0] = -sp;
	float crcy = cr * cy, crsy = cr * sy, srcy = sr * cy, srsy = sr * sy;
	matrix[0][1] = sp * srcy - crsy;
	matrix[1][1] = sp * srsy + crcy;
	matrix[2][1] = sr * cp;
	matrix[0][2] = sp * crcy + srsy;
	matrix[1][2] = sp * crsy - srcy;
	matrix[2][2] = cr * cp;
}

Vec3 Transform(const float matrix[3][3], Vec3 origin, Vec3 point) {
	Vec3 world;
	for (int row = 0; row < 3; row++) {
		world[row] = matrix[row][0] * point.x + matrix[row][1] * point.y + matrix[row][2] * point.z + origin[row];
	}
	return world;
}

// Whether the segment from start along delta, up to maxFraction of it,
// touches the box.
bool SegmentTouchesBox(Vec3 start, Vec3 delta, Vec3 mins, Vec3 maxs, float maxFraction) {
	float enter = 0.0f, leave = maxFraction;
	for (int axis = 0; axis < 3; axis++) {
		if (delta[axis] == 0.0f) {
			if (start[axis] < mins[axis] || start[axis] > maxs[axis]) {
				return false;
			}
			continue;
		}
		float inverse = 1.0f / delta[axis];
		float t0 = (mins[axis] - start[axis]) * inverse;
		float t1 = (maxs[axis] - start[axis]) * inverse;
		enter = std::max(enter, std::min(t0, t1));
		leave = std::min(leave, std::max(t0, t1));
		if (enter > leave) {
			return false;
		}
	}
	return true;
}

// Whether outward planes with these unit normals bound a volume: no
// direction d leads away from all of them (n . d <= 0 for every n), that is
// the normals positively span space. The six cones over the faces of a cube
// around the origin hold every direction; each is clipped by the half-spaces
// n . d <= kConeTolerance in turn (Sutherland and Hodgman's polygon clip on
// the cone's cross-section, its extreme rays), and the normals bound a
// volume when no cone keeps a direction. A flat piece's two planes, an empty
// one's none and a mesh open to one side do not.
bool NormalsBoundAVolume(const std::vector<Vec3> &normals) {
	using Ray = std::array<double, 3>;
	auto dot = [](Vec3 normal, const Ray &ray) { return normal.x * ray[0] + normal.y * ray[1] + normal.z * ray[2]; };
	for (int cone = 0; cone < 6; cone++) {
		int axis = cone / 2, u = (axis + 1) % 3, v = (axis + 2) % 3;
		double sign = cone % 2 == 0 ? 1.0 : -1.0;
		std::vector<Ray> rays;
		for (auto [du, dv] : {std::pair{1.0, 1.0}, {-1.0, 1.0}, {-1.0, -1.0}, {1.0, -1.0}}) {
			Ray ray{};
			ray[size_t(axis)] = sign;
			ray[size_t(u)] = du;
			ray[size_t(v)] = dv;
			rays.push_back(ray);
		}
		for (Vec3 normal : normals) {
			std::vector<Ray> kept;
			for (size_t i = 0; i < rays.size(); i++) {
				const Ray &from = rays[i], &to = rays[(i + 1) % rays.size()];
				double fromSide = dot(normal, from), toSide = dot(normal, to);
				bool isFromKept = fromSide <= kConeTolerance, isToKept = toSide <= kConeTolerance;
				if (isFromKept) {
					kept.push_back(from);
				}
				if (isFromKept != isToKept) {
					double t = (fromSide - kConeTolerance) / (fromSide - toSide);
					Ray between{};
					double length = 0.0;
					for (size_t k = 0; k < 3; k++) {
						between[k] = from[k] + t * (to[k] - from[k]);
						length += between[k] * between[k];
					}
					length = std::sqrt(length);
					for (double &component : between) {
						component /= length;
					}
					kept.push_back(between);
				}
			}
			rays = std::move(kept);
			if (rays.empty()) {
				break;
			}
		}
		if (!rays.empty()) {
			return false;
		}
	}
	return true;
}

// The parsed files of one model, read once per map.
struct ModelFiles {
	std::optional<ModelHull> hull;
	bool hasPhy = false;
	std::optional<CollisionModel> collision;  // when the .phy is there and parses
};

class ModelCache {
public:
	explicit ModelCache(const GameFiles &files) : files_(files) {}

	const ModelFiles &Get(const std::string &model) {
		auto found = models_.find(model);
		if (found != models_.end()) {
			return found->second;
		}
		ModelFiles entry;
		if (std::optional<std::vector<uint8_t>> mdl = files_.Read(model)) {
			Result<ModelHull> hull = ParseModelHull(*mdl);
			if (hull) entry.hull = *hull.value;
		}
		std::string phyPath = model.size() > 4 ? model.substr(0, model.size() - 4) + ".phy" : model;
		if (entry.hull) {
			if (std::optional<std::vector<uint8_t>> phy = files_.Read(phyPath)) {
				entry.hasPhy = true;
				Result<CollisionModel> collision = ParseCollisionModel(*phy);
				if (collision) entry.collision = std::move(*collision.value);
			}
		}
		return models_.emplace(model, std::move(entry)).first->second;
	}

private:
	const GameFiles &files_;
	std::unordered_map<std::string, ModelFiles> models_;
};

}  // namespace

PropCollision PropCollision::Build(const std::vector<StaticProp> &props, const GameFiles &files) {
	PropCollision collision;
	PropStats &stats = collision.stats_;
	stats.total = int(props.size());
	stats.unreadablePakEntries = files.GetPakFile() ? files.GetPakFile()->UnreadableCount() : 0;
	ModelCache cache(files);
	for (const StaticProp &prop : props) {
		if (prop.solid != solid::kBbox && prop.solid != solid::kVphysics) {
			stats.notSolid++;
			continue;
		}
		const ModelFiles &model = cache.Get(prop.model);
		if (!model.hull) {
			stats.missingModel++;
			continue;
		}
		if (prop.solid == solid::kBbox) {
			const float identity[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
			collision.AddBox(model.hull->mins, model.hull->maxs, identity, prop.origin);
			stats.hullBox++;
			continue;
		}
		if (!model.hasPhy) {
			stats.noCollisionModel++;
			continue;
		}
		float rotation[3][3];
		AngleMatrix(prop.angles, rotation);
		if (!model.collision) {
			collision.AddBox(model.hull->mins, model.hull->maxs, rotation, prop.origin);
			stats.hullFallback++;
			continue;
		}
		for (const ConvexPiece &piece : model.collision->pieces) {
			std::vector<Vec3> world;
			world.reserve(piece.vertices.size());
			for (Vec3 vertex : piece.vertices) {
				world.push_back(Transform(rotation, prop.origin, vertex));
			}
			collision.AddPiece(world, piece.triangles);
		}
		stats.collisionModel++;
	}
	stats.pieces = collision.pieces_.size();
	stats.piecesWithoutVolume = size_t(std::count_if(collision.pieces_.begin(), collision.pieces_.end(),
	                                                 [](const Piece &piece) { return piece.raysClipBevels; }));
	stats.planes = collision.planes_.size();
	collision.pieceOrder_.resize(collision.pieces_.size());
	for (size_t i = 0; i < collision.pieceOrder_.size(); i++) {
		collision.pieceOrder_[i] = i;
	}
	if (!collision.pieces_.empty()) {
		collision.BuildNodes(0, collision.pieces_.size());
	}
	return collision;
}

// The polytope of a convex piece: one outward plane per face (the centroid
// lies behind each), coplanar triangles merged, then the bevels a box needs:
// the six axial planes and, for every edge, the planes along the edge
// crossed with each axis, each at the piece's support distance. With them a
// box offsets the planes to its exact Minkowski sum with the piece (the
// separating axes of a box and a convex polytope). Rays clip the faces
// alone, unless those do not bound a volume (a zero-size or flat hull, a
// piece whose triangles are all degenerate or that is open to one side):
// then rays clip the bevels too. Each bevel is a support plane of the
// piece's vertices, so it never cuts into them.
void PropCollision::AddPiece(const std::vector<Vec3> &vertices, const std::vector<std::array<uint16_t, 3>> &triangles) {
	if (vertices.empty()) {
		return;
	}
	Piece piece;
	piece.firstPlane = planes_.size();
	piece.mins = piece.maxs = vertices[0];
	double centroid[3] = {0, 0, 0};
	for (Vec3 vertex : vertices) {
		for (int axis = 0; axis < 3; axis++) {
			piece.mins[axis] = std::min(piece.mins[axis], vertex[axis]);
			piece.maxs[axis] = std::max(piece.maxs[axis], vertex[axis]);
			centroid[axis] += vertex[axis];
		}
	}
	Vec3 center{float(centroid[0] / double(vertices.size())), float(centroid[1] / double(vertices.size())),
	            float(centroid[2] / double(vertices.size()))};
	auto isKnown = [&](Vec3 normal, float dist) {
		for (size_t i = piece.firstPlane; i < planes_.size(); i++) {
			if (Dot(planes_[i].normal, normal) > kSameNormal && std::fabs(planes_[i].dist - dist) < kSameDist) {
				return true;
			}
		}
		return false;
	};
	// A bevel along a direction: the plane touching the piece's farthest vertex.
	auto addBevel = [&](const double direction[3]) {
		double length = std::sqrt(direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2]);
		if (length < kMinNormalLength) {
			return;
		}
		Vec3 normal{float(direction[0] / length), float(direction[1] / length), float(direction[2] / length)};
		for (Vec3 side : {normal, normal * -1.0f}) {
			float dist = -FLT_MAX;
			for (Vec3 vertex : vertices) {
				dist = std::max(dist, Dot(side, vertex));
			}
			if (!isKnown(side, dist)) {
				planes_.push_back({side, dist, true});
			}
		}
	};
	for (const auto &triangle : triangles) {
		Vec3 a = vertices[triangle[0]], b = vertices[triangle[1]], c = vertices[triangle[2]];
		double e1[3] = {double(b.x) - a.x, double(b.y) - a.y, double(b.z) - a.z};
		double e2[3] = {double(c.x) - a.x, double(c.y) - a.y, double(c.z) - a.z};
		double n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
		double length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
		if (length < kMinNormalLength) {
			continue;
		}
		Vec3 normal{float(n[0] / length), float(n[1] / length), float(n[2] / length)};
		float dist = Dot(normal, a);
		if (Dot(normal, center) > dist) {
			normal = normal * -1.0f;
			dist = -dist;
		}
		if (!isKnown(normal, dist)) {
			planes_.push_back({normal, dist, false});
		}
	}
	std::vector<Vec3> faceNormals;
	for (size_t i = piece.firstPlane; i < planes_.size(); i++) {
		faceNormals.push_back(planes_[i].normal);
	}
	piece.raysClipBevels = !NormalsBoundAVolume(faceNormals);
	for (int axis = 0; axis < 3; axis++) {
		double direction[3] = {0, 0, 0};
		direction[axis] = 1.0;
		addBevel(direction);
	}
	for (const auto &triangle : triangles) {
		for (int corner = 0; corner < 3; corner++) {
			Vec3 a = vertices[triangle[corner]], b = vertices[triangle[(corner + 1) % 3]];
			double edge[3] = {double(b.x) - a.x, double(b.y) - a.y, double(b.z) - a.z};
			for (int axis = 0; axis < 3; axis++) {
				// The edge crossed with the axis.
				double direction[3] = {0, 0, 0};
				int next = (axis + 1) % 3, last = (axis + 2) % 3;
				direction[next] = edge[last];
				direction[last] = -edge[next];
				addBevel(direction);
			}
		}
	}
	piece.planeCount = planes_.size() - piece.firstPlane;
	pieces_.push_back(piece);
}

void PropCollision::AddBox(Vec3 mins, Vec3 maxs, const float rotation[3][3], Vec3 origin) {
	std::vector<Vec3> corners;
	for (int corner = 0; corner < 8; corner++) {
		Vec3 local{(corner & 1) ? maxs.x : mins.x, (corner & 2) ? maxs.y : mins.y, (corner & 4) ? maxs.z : mins.z};
		corners.push_back(Transform(rotation, origin, local));
	}
	// Two triangles per face, by corner bits: -x, +x, -y, +y, -z, +z.
	static constexpr uint16_t kFaces[6][4] = {{0, 2, 6, 4}, {1, 5, 7, 3}, {0, 4, 5, 1},
	                                          {2, 3, 7, 6}, {0, 1, 3, 2}, {4, 6, 7, 5}};
	std::vector<std::array<uint16_t, 3>> triangles;
	for (const auto &face : kFaces) {
		triangles.push_back({face[0], face[1], face[2]});
		triangles.push_back({face[0], face[2], face[3]});
	}
	AddPiece(corners, triangles);
}

// Splits pieceOrder_[first, first + count) at the median of the pieces'
// centers along the longest axis of their box. Returns the node's index.
size_t PropCollision::BuildNodes(size_t first, size_t count) {
	size_t index = nodes_.size();
	nodes_.emplace_back();
	Vec3 mins{FLT_MAX, FLT_MAX, FLT_MAX}, maxs{-FLT_MAX, -FLT_MAX, -FLT_MAX};
	for (size_t i = first; i < first + count; i++) {
		const Piece &piece = pieces_[pieceOrder_[i]];
		for (int axis = 0; axis < 3; axis++) {
			mins[axis] = std::min(mins[axis], piece.mins[axis]);
			maxs[axis] = std::max(maxs[axis], piece.maxs[axis]);
		}
	}
	nodes_[index].mins = mins;
	nodes_[index].maxs = maxs;
	if (count <= kLeafPieces) {
		nodes_[index].first = first;
		nodes_[index].count = count;
		return index;
	}
	int axis = 0;
	for (int candidate = 1; candidate < 3; candidate++) {
		if (maxs[candidate] - mins[candidate] > maxs[axis] - mins[axis]) axis = candidate;
	}
	auto center = [&](size_t piece) { return pieces_[piece].mins[axis] + pieces_[piece].maxs[axis]; };
	size_t half = count / 2;
	auto begin = pieceOrder_.begin() + std::ptrdiff_t(first);
	std::nth_element(begin, begin + std::ptrdiff_t(half), begin + std::ptrdiff_t(count),
	                 [&](size_t a, size_t b) { return center(a) < center(b); });
	BuildNodes(first, half);
	size_t second = BuildNodes(first + half, count - half);
	nodes_[index].second = second;
	return index;
}

void PropCollision::Clip(const PropRay &ray, TraceResult &trace) const {
	if (nodes_.empty()) {
		return;
	}
	Vec3 slack = ray.extents + Vec3{kBoxSlack, kBoxSlack, kBoxSlack};
	Vec3 end = ray.start + ray.delta;
	// The median split keeps the depth near log2 of the piece count, far below
	// the stack's size.
	size_t pending[kMaxDepth];
	size_t pendingCount = 0;
	pending[pendingCount++] = 0;
	while (pendingCount > 0 && trace.fraction > 0.0f) {
		size_t nodeIndex = pending[--pendingCount];
		const Node &node = nodes_[nodeIndex];
		if (!SegmentTouchesBox(ray.start, ray.delta, node.mins - slack, node.maxs + slack, trace.fraction)) {
			continue;
		}
		if (node.count == 0) {
			pending[pendingCount++] = node.second;
			pending[pendingCount++] = nodeIndex + 1;
			continue;
		}
		for (size_t i = node.first; i < node.first + node.count; i++) {
			const Piece &piece = pieces_[pieceOrder_[i]];
			if (SegmentTouchesBox(ray.start, ray.delta, piece.mins - slack, piece.maxs + slack, trace.fraction)) {
				ClipPiece(piece, ray, end, trace);
			}
		}
	}
}

// The piece's planes clipped like a brush's sides (ConvexClip of
// trace_info.h).
void PropCollision::ClipPiece(const Piece &piece, const PropRay &ray, Vec3 end, TraceResult &trace) const {
	detail::ConvexClip clip;
	for (size_t i = piece.firstPlane; i < piece.firstPlane + piece.planeCount; i++) {
		const Plane &plane = planes_[i];
		if (ray.isPoint && plane.isBevel && !piece.raysClipBevels) {
			continue;
		}
		float dist = ray.isPoint ? plane.dist : plane.dist + DotProductAbs(plane.normal, ray.extents);
		if (!clip.Cross(Dot(ray.start, plane.normal) - dist, Dot(end, plane.normal) - dist, int(i))) {
			return;
		}
	}
	// A start inside the piece ends the trace there, whether or not it gets
	// out: unlike a brush, which lets a trace leave it, that is what matched
	// the plugin's replays more often.
	if (!clip.StartsOutside()) {
		trace.startSolid = true;
		trace.fraction = 0.0f;
		if (!clip.GetsOut()) {
			trace.allSolid = true;
			trace.fractionLeftSolid = 1.0f;
		}
		return;
	}
	if (clip.Meets() && clip.Enter() < trace.fraction) {
		const Plane &plane = planes_[size_t(clip.EnterPlane())];
		trace.fraction = clip.Enter();
		trace.planeNormal = plane.normal;
		trace.planeDist = plane.dist;
	}
}

}  // namespace director::bsp
