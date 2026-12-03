// Copyright 2026 ETF2L Contributors, Dave
//
// Displacement collision (see displacement.h for the sources).
#include "director/bsp/displacement.h"

#include <cfloat>
#include <cmath>

namespace director::bsp::detail {

namespace {

// A ray hit this far beyond either end of the ray, as a fraction of its
// length, still counts, at the end.
constexpr float kRayEndTolerance = 1e-3f;
// Triangles more nearly parallel to a ray than this are missed.
constexpr double kParallelDeterminant = 1e-6;
// A swept box's entry and exit closer than this still meet.
constexpr float kOverlapTolerance = 0.001f;
// MASK_OPAQUE of public/bspflags.h: rays pass through a displacement with
// none of these contents (a grate or window).
constexpr int kMaskOpaque = 0x1 | 0x4000 | 0x80;
// The displacement's bounds are this much larger than its surface.
constexpr float kBoundsMargin = 1.0f;

// The unit vector along v; the FLT_EPSILON keeps a zero vector from dividing
// by zero (it stays zero).
Vec3 NormalizeGuarded(Vec3 v) {
	float inverseLength = 1.0f / (std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z) + FLT_EPSILON);
	return v * inverseLength;
}

float AbsDot(Vec3 a, Vec3 b) { return std::fabs(a.x * b.x) + std::fabs(a.y * b.y) + std::fabs(a.z * b.z); }

Vec3 Lerp(Vec3 from, Vec3 to, float t) { return from + (to - from) * t; }

void GrowBounds(Vec3 point, Vec3 &mins, Vec3 &maxs) {
	for (int axis = 0; axis < 3; axis++) {
		if (point[axis] < mins[axis]) mins[axis] = point[axis];
		if (point[axis] > maxs[axis]) maxs[axis] = point[axis];
	}
}

float Smaller(float a, float b) { return a < b ? a : b; }
float Larger(float a, float b) { return a > b ? a : b; }

// The slab test of the sweep against a box grown by growth on every side:
// whether they meet for some t in [0, 1].
bool SweepMeetsBox(const Sweep &sweep, Vec3 growth, Vec3 boxMins, Vec3 boxMaxs) {
	float enter = 0.0f, exit = 1.0f;
	for (int axis = 0; axis < 3; axis++) {
		float toMin = ((boxMins[axis] - sweep.start[axis]) - growth[axis]) * sweep.invDelta[axis];
		float toMax = ((boxMaxs[axis] - sweep.start[axis]) + growth[axis]) * sweep.invDelta[axis];
		enter = Larger(enter, Smaller(toMin, toMax));
		exit = Smaller(exit, Larger(toMin, toMax));
	}
	return enter <= exit;
}

// The test of the separating axis that is an edge crossed with a box axis
// (Akenine-Moeller): the two distinct projections of the triangle against the
// box's projection radius.
bool OverlapsAlong(float projectionA, float projectionB, float radius) {
	float low = Smaller(projectionA, projectionB), high = Larger(projectionA, projectionB);
	return !(low > radius || high < -radius);
}

// The signed distances of the box's corner nearest the plane from it at the
// sweep's start and end: the plane pushed out by the box's extent along its
// normal.
void PlaneDistances(const Sweep &sweep, Vec3 normal, float dist, float &startDist, float &endDist) {
	float pushedDist = dist + AbsDot(normal, sweep.extents);
	startDist = Dot(normal, sweep.start) - pushedDist;
	endDist = Dot(normal, sweep.end) - pushedDist;
}

// The entry and exit of a swept box into a triangle's volume.
struct VolumeClip {
	float enter = 0.0f;
	float exit = 1.0f;
	bool hasEntered = false;
	Vec3 enterNormal;
	float enterDist = 0.0f;

	// False when the sweep stays in front of the plane: it misses the volume.
	bool Cross(float startDist, float endDist, Vec3 normal, float dist) {
		if (startDist > 0.0f && endDist > 0.0f) {
			return false;
		}
		if (startDist < 0.0f && endDist < 0.0f) {
			return true;
		}
		float span = startDist - endDist;
		if (startDist >= 0.0f && endDist <= 0.0f) {
			float t = span != 0.0f ? (startDist - kDispDistEpsilon) / span : 0.0f;
			if (!hasEntered || t > enter) {
				enter = t;
				hasEntered = true;
				enterNormal = normal;
				enterDist = dist;
			}
			return true;
		}
		float t = span != 0.0f ? (startDist + kDispDistEpsilon) / span : 0.0f;
		if (t < exit) {
			exit = t;
		}
		return true;
	}
};

}  // namespace

std::vector<DispSource> DisplacementSourcesOf(const BspFile &file) {
	std::vector<int> faceOfDisp(file.dispInfos.size(), -1);
	for (size_t i = 0; i < file.faces.size(); i++) {
		int dispinfo = file.faces[i].dispinfo;
		if (dispinfo >= 0 && size_t(dispinfo) < file.dispInfos.size()) {
			faceOfDisp[size_t(dispinfo)] = int(i);
		}
	}
	std::vector<DispSource> sources;
	size_t nextVertex = 0;
	for (size_t i = 0; i < file.dispInfos.size(); i++) {
		if (faceOfDisp[i] < 0) {
			continue;
		}
		const DispInfo &dispInfo = file.dispInfos[i];
		size_t side = (size_t{1} << dispInfo.power) + 1;
		const DispVert *vertices = &file.dispVerts[nextVertex];
		nextVertex += side * side;
		const Face &face = file.faces[size_t(faceOfDisp[i])];
		if (face.numEdges != 4) {
			continue;
		}
		DispSource source;
		source.dispInfo = i;
		for (int j = 0; j < 4; j++) {
			int32_t edge = file.surfEdges[size_t(face.firstEdge + j)];
			uint16_t vertex = edge < 0 ? file.edges[size_t(-edge) * 2 + 1] : file.edges[size_t(edge) * 2];
			source.corners[j] = file.vertices[vertex];
		}
		source.startPosition = dispInfo.startPosition;
		source.power = dispInfo.power;
		source.minTess = dispInfo.minTess;
		source.contents = dispInfo.contents;
		source.vertices = vertices;
		sources.push_back(source);
	}
	return sources;
}

std::vector<Vec3> SurfaceVerticesOf(const DispSource &source) {
	// The base face's corners from the one nearest the start position on.
	int startCorner = 0;
	float nearest = FLT_MAX;
	for (int i = 0; i < 4; i++) {
		Vec3 offset = source.startPosition - source.corners[i];
		float distanceSq = Dot(offset, offset);
		if (distanceSq < nearest) {
			nearest = distanceSq;
			startCorner = i;
		}
	}
	Vec3 corners[4];
	for (int i = 0; i < 4; i++) {
		corners[i] = source.corners[(i + startCorner) % 4];
	}

	// The grid over the base face, rows from corner 0 toward corner 1 (and 3
	// toward 2), each vertex pushed out along its vector.
	int quads = 1 << source.power;
	int side = quads + 1;
	std::vector<Vec3> vertices(size_t(side) * size_t(side));
	for (int row = 0; row < side; row++) {
		float alongRow = float(row) / float(quads);
		Vec3 rowStart = Lerp(corners[0], corners[1], alongRow);
		Vec3 rowEnd = Lerp(corners[3], corners[2], alongRow);
		for (int column = 0; column < side; column++) {
			const DispVert &offset = source.vertices[row * side + column];
			Vec3 flat = Lerp(rowStart, rowEnd, float(column) / float(quads));
			vertices[size_t(row * side + column)] = flat + offset.vector * offset.dist;
		}
	}
	return vertices;
}

Displacement::Displacement(const DispSource &source) {
	contents_ = source.contents;
	if ((uint32_t(source.minTess) & 0x80000000u) != 0) {
		flags_ = int(uint32_t(source.minTess) & ~0x80000000u);
	}
	quads_ = 1 << source.power;
	int side = quads_ + 1;
	vertices_ = SurfaceVerticesOf(source);

	// Two triangles per quad, the diagonal alternating like a checkerboard.
	triangles_.reserve(size_t(quads_) * size_t(quads_) * 2);
	auto addTriangle = [this](int a, int b, int c) {
		Triangle triangle{};
		triangle.corners[0] = uint16_t(a);
		triangle.corners[1] = uint16_t(b);
		triangle.corners[2] = uint16_t(c);
		BuildPlanes(triangle);
		triangles_.push_back(triangle);
	};
	for (int row = 0; row < quads_; row++) {
		for (int column = 0; column < quads_; column++) {
			int i = row * side + column;
			if (i % 2 == 1) {
				addTriangle(i, i + side, i + 1);
				addTriangle(i + 1, i + side, i + side + 1);
			} else {
				addTriangle(i, i + side, i + side + 1);
				addTriangle(i, i + side + 1, i + 1);
			}
		}
	}

	nodes_.emplace_back();
	BuildNode(0, 0, 0, quads_);
	Vec3 margin{kBoundsMargin, kBoundsMargin, kBoundsMargin};
	mins_ = nodes_[0].mins - margin;
	maxs_ = nodes_[0].maxs + margin;
}

void Displacement::BuildNode(int index, int column, int row, int size) {
	Vec3 mins{FLT_MAX, FLT_MAX, FLT_MAX}, maxs{-FLT_MAX, -FLT_MAX, -FLT_MAX};
	if (size == 1) {
		int firstTriangle = (row * quads_ + column) * 2;
		for (int which = 0; which < 2; which++) {
			for (uint16_t corner : triangles_[size_t(firstTriangle + which)].corners) {
				GrowBounds(vertices_[corner], mins, maxs);
			}
		}
		nodes_[size_t(index)].firstTriangle = firstTriangle;
		nodes_[size_t(index)].mins = mins;
		nodes_[size_t(index)].maxs = maxs;
		return;
	}
	// The children in the order of the interleaved bits: column first.
	const int offsets[4][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 1}};
	int half = size / 2;
	int firstChild = int(nodes_.size());
	nodes_.resize(nodes_.size() + 4);
	nodes_[size_t(index)].firstChild = firstChild;
	for (int child = 0; child < 4; child++) {
		BuildNode(firstChild + child, column + offsets[child][0] * half, row + offsets[child][1] * half, half);
		GrowBounds(nodes_[size_t(firstChild + child)].mins, mins, maxs);
		GrowBounds(nodes_[size_t(firstChild + child)].maxs, mins, maxs);
	}
	nodes_[size_t(index)].mins = mins;
	nodes_[size_t(index)].maxs = maxs;
}

// The face plane and the planes through each edge parallel to each axis,
// facing away from the triangle; an edge plane parallel to a second axis is
// one of the triangle's box planes and left out.
void Displacement::BuildPlanes(Triangle &triangle) const {
	Vec3 a = vertices_[triangle.corners[0]];
	Vec3 b = vertices_[triangle.corners[1]];
	Vec3 c = vertices_[triangle.corners[2]];
	triangle.face.normal = NormalizeGuarded(Cross(c - a, b - a));
	triangle.face.dist = Dot(triangle.face.normal, a);
	triangle.mins = triangle.maxs = a;
	GrowBounds(b, triangle.mins, triangle.maxs);
	GrowBounds(c, triangle.mins, triangle.maxs);

	const Vec3 corners[3] = {a, b, c};
	triangle.planeCount = 0;
	for (int axis = 0; axis < 3; axis++) {
		for (int edge = 0; edge < 3; edge++) {
			Vec3 from = corners[edge];
			Vec3 along = corners[(edge + 1) % 3] - from;
			Vec3 opposite = corners[(edge + 2) % 3];
			// The edge crossed with the axis.
			Vec3 normal;
			if (axis == 0) normal = {0.0f, along.z, -along.y};
			if (axis == 1) normal = {-along.z, 0.0f, along.x};
			if (axis == 2) normal = {along.y, -along.x, 0.0f};
			normal = NormalizeGuarded(normal);
			if (normal[(axis + 1) % 3] == 0.0f || normal[(axis + 2) % 3] == 0.0f) {
				continue;
			}
			float dist = Dot(normal, from);
			float oppositeDist = Dot(normal, opposite);
			bool isOppositeInFront = !(std::fabs(oppositeDist - dist) < kDispDistEpsilon) && oppositeDist > dist;
			if (isOppositeInFront) {
				normal[(axis + 1) % 3] = -normal[(axis + 1) % 3];
				normal[(axis + 2) % 3] = -normal[(axis + 2) % 3];
				dist = -dist;
			}
			triangle.planes[triangle.planeCount++] = {normal, dist};
		}
	}
	triangle.planes[triangle.planeCount++] = triangle.face;
}

int Displacement::SweptLeaves(const Sweep &sweep, int (&leaves)[kMaxLeaves]) const {
	Vec3 growth = sweep.extents + Vec3{kDispDistEpsilon, kDispDistEpsilon, kDispDistEpsilon};
	int count = 0;
	int pending[4 * 5];  // three below each level of at most five, plus one
	int pendingCount = 0;
	pending[pendingCount++] = 0;
	while (pendingCount > 0) {
		const Node &node = nodes_[size_t(pending[--pendingCount])];
		if (node.firstChild < 0) {
			leaves[count++] = node.firstTriangle;
			continue;
		}
		for (int child = 3; child >= 0; child--) {
			const Node &box = nodes_[size_t(node.firstChild + child)];
			if (SweepMeetsBox(sweep, growth, box.mins, box.maxs)) {
				pending[pendingCount++] = node.firstChild + child;
			}
		}
	}
	return count;
}

bool Displacement::TraceRay(const Sweep &sweep, TraceResult &trace) const {
	if ((flags_ & kDispNoRayCollision) != 0 || (contents_ & kMaskOpaque) == 0) {
		return false;
	}
	int leaves[kMaxLeaves];
	int leafCount = SweptLeaves(sweep, leaves);
	const Triangle *nearest = nullptr;
	for (int i = 0; i < leafCount; i++) {
		for (int which = 0; which < 2; which++) {
			const Triangle &triangle = triangles_[size_t(leaves[i] + which)];
			float fraction = RayHit(sweep, triangle);
			if (fraction >= 0.0f && fraction < trace.fraction) {
				trace.fraction = fraction;
				nearest = &triangle;
			}
		}
	}
	if (!nearest) {
		return false;
	}
	trace.planeNormal = nearest->face.normal;
	trace.planeDist = nearest->face.dist;
	return true;
}

// Moeller and Trumbore's test against the triangle's front face: the
// fraction of the ray where it meets it, -1 for a miss.
float Displacement::RayHit(const Sweep &sweep, const Triangle &triangle) const {
	Vec3 origin = vertices_[triangle.corners[0]];
	Vec3 edge1 = vertices_[triangle.corners[2]] - origin;
	Vec3 edge2 = vertices_[triangle.corners[1]] - origin;
	if (Dot(Cross(edge1, edge2), sweep.delta) >= 0.0f) {
		return -1.0f;  // a back face, or parallel
	}
	Vec3 p = Cross(sweep.delta, edge2);
	float determinant = Dot(p, edge1);
	if (std::fabs(determinant) < kParallelDeterminant) {
		return -1.0f;
	}
	float inverse = 1.0f / determinant;
	Vec3 toStart = sweep.start - origin;
	float u = Dot(p, toStart) * inverse;
	if (u < 0.0f || u > 1.0f) {
		return -1.0f;
	}
	Vec3 q = Cross(toStart, edge1);
	float v = Dot(q, sweep.delta) * inverse;
	if (v < 0.0f || u + v > 1.0f) {
		return -1.0f;
	}
	float t = Dot(q, edge2) * inverse;
	if (t < -kRayEndTolerance || t > 1.0f + kRayEndTolerance) {
		return -1.0f;
	}
	return t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
}

bool Displacement::SweepBox(const Sweep &sweep, TraceResult &trace) const {
	if ((flags_ & kDispNoHullCollision) != 0) {
		return false;
	}
	float fractionBefore = trace.fraction;
	int leaves[kMaxLeaves];
	int leafCount = SweptLeaves(sweep, leaves);
	for (int i = 0; i < leafCount; i++) {
		SweepTriangle(sweep, triangles_[size_t(leaves[i])], trace);
		SweepTriangle(sweep, triangles_[size_t(leaves[i] + 1)], trace);
	}
	return trace.fraction < fractionBefore;
}

// The box against the triangle's volume: its box planes first (z, y, x;
// each min then max), then the edge planes and the face, all pushed out by
// the box's extent.
void Displacement::SweepTriangle(const Sweep &sweep, const Triangle &triangle, TraceResult &trace) const {
	if (Dot(triangle.face.normal, sweep.delta) > kDispDistEpsilon) {
		return;  // moving away from the front face
	}
	VolumeClip clip;
	for (int axis = 2; axis >= 0; axis--) {
		Vec3 minNormal, maxNormal;
		minNormal[axis] = -1.0f;
		maxNormal[axis] = 1.0f;
		float minStart = (triangle.mins[axis] - sweep.extents[axis]) - sweep.start[axis];
		if (!clip.Cross(minStart, minStart - sweep.delta[axis], minNormal, -triangle.mins[axis])) {
			return;
		}
		float maxStart = sweep.start[axis] - (triangle.maxs[axis] + sweep.extents[axis]);
		if (!clip.Cross(maxStart, maxStart + sweep.delta[axis], maxNormal, triangle.maxs[axis])) {
			return;
		}
	}
	for (int i = 0; i < triangle.planeCount; i++) {
		const Plane &plane = triangle.planes[i];
		float startDist, endDist;
		PlaneDistances(sweep, plane.normal, plane.dist, startDist, endDist);
		if (!clip.Cross(startDist, endDist, plane.normal, plane.dist)) {
			return;
		}
	}
	bool isInside = clip.enter < clip.exit || std::fabs(clip.enter - clip.exit) < kOverlapTolerance;
	if (!isInside || !clip.hasEntered || !(clip.enter < trace.fraction)) {
		return;
	}
	trace.fraction = clip.enter < 0.0f ? 0.0f : clip.enter;
	trace.planeNormal = clip.enterNormal;
	trace.planeDist = clip.enterDist;
}

bool Displacement::OverlapsBox(Vec3 absMins, Vec3 absMaxs) const {
	if ((flags_ & kDispNoHullCollision) != 0) {
		return false;
	}
	Vec3 center = (absMins + absMaxs) * 0.5f;
	Vec3 halfSize = absMaxs - center;
	int pending[4 * 5];
	int pendingCount = 0;
	pending[pendingCount++] = 0;
	while (pendingCount > 0) {
		const Node &node = nodes_[size_t(pending[--pendingCount])];
		if (node.firstChild < 0) {
			if (TriangleOverlapsBox(triangles_[size_t(node.firstTriangle)], center, halfSize) ||
			    TriangleOverlapsBox(triangles_[size_t(node.firstTriangle + 1)], center, halfSize)) {
				return true;
			}
			continue;
		}
		for (int child = 3; child >= 0; child--) {
			const Node &box = nodes_[size_t(node.firstChild + child)];
			bool isApart = false;
			for (int axis = 0; axis < 3; axis++) {
				isApart = isApart || absMins[axis] > box.maxs[axis] || box.mins[axis] > absMaxs[axis];
			}
			if (!isApart) {
				pending[pendingCount++] = node.firstChild + child;
			}
		}
	}
	return false;
}

// Akenine-Moeller's separating axis test of a box against a triangle: the
// box's axes, the nine edges crossed with them, and the triangle's plane.
bool Displacement::TriangleOverlapsBox(const Triangle &triangle, Vec3 center, Vec3 halfSize) const {
	Vec3 v0 = vertices_[triangle.corners[0]] - center;
	Vec3 v1 = vertices_[triangle.corners[1]] - center;
	Vec3 v2 = vertices_[triangle.corners[2]] - center;
	for (int axis = 0; axis < 3; axis++) {
		float low = Smaller(Smaller(v0[axis], v1[axis]), v2[axis]);
		float high = Larger(Larger(v0[axis], v1[axis]), v2[axis]);
		if (low > halfSize[axis] || high < -halfSize[axis]) {
			return false;
		}
	}
	// Per edge, across x, y and z: the two vertices whose projections differ.
	const Vec3 *vertices[3] = {&v0, &v1, &v2};
	const int pairs[3][3][2] = {
		{{0, 2}, {0, 2}, {1, 2}},
		{{0, 2}, {0, 2}, {0, 1}},
		{{0, 1}, {0, 1}, {1, 2}},
	};
	const Vec3 edges[3] = {v1 - v0, v2 - v1, v0 - v2};
	for (int edge = 0; edge < 3; edge++) {
		Vec3 e = edges[edge];
		for (int axis = 0; axis < 3; axis++) {
			const Vec3 &pa = *vertices[pairs[edge][axis][0]];
			const Vec3 &pb = *vertices[pairs[edge][axis][1]];
			float projectionA, projectionB, radius;
			if (axis == 0) {
				projectionA = e.z * pa.y - e.y * pa.z;
				projectionB = e.z * pb.y - e.y * pb.z;
				radius = std::fabs(e.z) * halfSize.y + std::fabs(e.y) * halfSize.z;
			} else if (axis == 1) {
				projectionA = -e.z * pa.x + e.x * pa.z;
				projectionB = -e.z * pb.x + e.x * pb.z;
				radius = std::fabs(e.z) * halfSize.x + std::fabs(e.x) * halfSize.z;
			} else {
				projectionA = e.y * pa.x - e.x * pa.y;
				projectionB = e.y * pb.x - e.x * pb.y;
				radius = std::fabs(e.y) * halfSize.x + std::fabs(e.x) * halfSize.y;
			}
			if (!OverlapsAlong(projectionA, projectionB, radius)) {
				return false;
			}
		}
	}
	// The plane: the box's corners furthest along and against its normal lie
	// on both sides.
	Vec3 normal = Cross(edges[0], edges[1]);
	Vec3 nearCorner, farCorner;
	for (int axis = 0; axis < 3; axis++) {
		nearCorner[axis] = (normal[axis] > 0.0f ? -halfSize[axis] : halfSize[axis]) - v0[axis];
		farCorner[axis] = (normal[axis] > 0.0f ? halfSize[axis] : -halfSize[axis]) - v0[axis];
	}
	if (Dot(normal, nearCorner) > 0.0f) {
		return false;
	}
	return Dot(normal, farCorner) >= 0.0f;
}

}  // namespace director::bsp::detail
