// Copyright 2026 ETF2L Contributors, Dave
//
// The collision of one displacement: its surface built from the BSP file as
// public/bspfile.h describes it (ddispinfo_t, CDispVert), split into
// triangles, and a quad tree of boxes over them for rays, swept boxes and box
// overlap tests.
//
// The surface counts as solid behind each triangle: a swept box meets a
// triangle where it meets the convex volume bounded by the triangle's box,
// its front face and the edge planes along each edge crossed with each axis,
// all pushed out by the box's extent (the separating axes of a box against a
// triangle, Akenine-Moeller's "Fast 3D Triangle-Box Overlap Testing", 2001).
// Rays meet the front faces with Moeller and Trumbore's ray triangle
// intersection (1997). The epsilon is DISPCOLL_DIST_EPSILON of
// public/dispcoll_common.h.
#pragma once

#include <cstdint>
#include <vector>

#include "director/bsp/bsp_file.h"
#include "director/bsp/trace_info.h"
#include "director/math.h"

namespace director::bsp::detail {

// A displacement as the BSP file gives it: the base face's four corners in
// winding order, the dispinfo's fields and its (2^power + 1)^2 vertices.
struct DispSource {
	size_t dispInfo = 0;  // its index in the file's dispinfo lump
	Vec3 corners[4];
	Vec3 startPosition;
	int power = 0;
	int minTess = 0;
	int contents = 0;
	const DispVert *vertices = nullptr;
};

// The displacements of a file whose references BspFile::Parse checked, in
// dispinfo order, each with the vertices following the previous one's; a
// dispinfo without a face takes none, one whose face is no quad takes its
// vertices but is left out. The sources point into the file's vertices.
std::vector<DispSource> DisplacementSourcesOf(const BspFile &file);

// The surface's (2^power + 1)^2 vertices by row and column: the grid over the
// base face from the corner nearest the start position on, rows from corner
// 0 toward corner 1 (and 3 toward 2), each vertex pushed out along its
// vector.
std::vector<Vec3> SurfaceVerticesOf(const DispSource &source);

// The surface flags a displacement keeps in minTess when its high bit is set
// (SURF_NO*_COLL of public/builddisp.h).
constexpr int kDispNoPhysicsCollision = 0x2;
constexpr int kDispNoHullCollision = 0x4;
constexpr int kDispNoRayCollision = 0x8;

class Displacement {
public:
	explicit Displacement(const DispSource &source);

	// The surface's bounds, one unit larger on every side.
	Vec3 Mins() const { return mins_; }
	Vec3 Maxs() const { return maxs_; }
	int Contents() const { return contents_; }

	// The nearest front face the ray meets before the trace's fraction: sets
	// the fraction and plane and returns true.
	bool TraceRay(const Sweep &sweep, TraceResult &trace) const;
	// The same for a swept box.
	bool SweepBox(const Sweep &sweep, TraceResult &trace) const;
	// Whether the box from absMins to absMaxs overlaps a triangle.
	bool OverlapsBox(Vec3 absMins, Vec3 absMaxs) const;

private:
	struct Plane {
		Vec3 normal;
		float dist = 0.0f;
	};
	// The triangle's corners are wound clockwise seen from its front.
	struct Triangle {
		uint16_t corners[3];
		Plane face;
		Vec3 mins, maxs;
		// The edge planes that are no axis planes, then the face.
		Plane planes[10];
		int planeCount = 0;
	};
	// A square of quads; a leaf is one quad, its two triangles.
	struct Node {
		Vec3 mins, maxs;
		int firstChild = -1;  // its four children follow each other; -1 for a leaf
		int firstTriangle = 0;
	};

	// Fills the node at index for the square of size quads from column and
	// row, and its subtree.
	void BuildNode(int index, int column, int row, int size);
	void BuildPlanes(Triangle &triangle) const;
	// The most leaves a tree has: 16 by 16 quads at power 4.
	static constexpr int kMaxLeaves = 256;
	// The leaves whose boxes the sweep, grown by the epsilon, passes through,
	// in the order of the tree (quads by row and column bits interleaved);
	// returns their count.
	int SweptLeaves(const Sweep &sweep, int (&leaves)[kMaxLeaves]) const;
	float RayHit(const Sweep &sweep, const Triangle &triangle) const;
	void SweepTriangle(const Sweep &sweep, const Triangle &triangle, TraceResult &trace) const;
	bool TriangleOverlapsBox(const Triangle &triangle, Vec3 center, Vec3 halfSize) const;

	int quads_ = 0;  // per row and column
	int flags_ = 0;
	int contents_ = 0;
	Vec3 mins_, maxs_;
	std::vector<Vec3> vertices_;
	std::vector<Triangle> triangles_;
	std::vector<Node> nodes_;  // the root first
};

}  // namespace director::bsp::detail
