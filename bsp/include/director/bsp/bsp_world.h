// Copyright 2026 ETF2L Contributors, Dave
//
// director::World over a BSP file's world model (model 0): rays and swept
// boxes against its brushes and displacements, and the leaf a point lies in.
//
// The brush collision is Quake 2's (qcommon/cmodel.c, released by id
// Software under the GPL; the same algorithm runs in ioquake3's cm_trace.c
// and Xash3D): the box's segment is walked down the BSP tree, near side
// first, split where it crosses a node's plane, with the box's extent along
// the plane and DIST_EPSILON added on both sides; in each leaf it is clipped
// against the leaf's brushes (ConvexClip in trace_info.h), and a trace that
// does not move tests which brushes hold its box instead. Axial box brushes
// take a slab test (Kay and Kajiya, 1986) instead of their six planes. The
// structures, contents and masks are those of the public Source SDK headers
// (public/bspfile.h, public/bspflags.h, public/cmodel.h, public/trace.h).
// Displacements are in displacement.h.
//
// Known differences from a trace on a game server:
// - The game's traces with a world-only filter also hit static props
//   (SourceMod's filters do not set TRACE_WORLD_ONLY, which leaves them
//   out, as public/engine/IEngineTrace.h notes). A world built with
//   PropCollision clips them after the world, approximately (see
//   prop_collision.h); one built without does not see them. Brush entities
//   (func_*) and every other entity are not part of it either.
// - The game server's floats depend on how the engine binary was compiled;
//   this assumes SSE float arithmetic without fused multiply-add, as the
//   build's -ffp-contract=off gives here.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "director/bsp/bsp_file.h"
#include "director/bsp/displacement.h"
#include "director/bsp/prop_collision.h"
#include "director/bsp/trace_info.h"
#include "director/world.h"

namespace director::bsp {

// CONTENTS_* and MASK_* of public/bspflags.h.
namespace contents {
constexpr int kSolid = 0x1;
constexpr int kWindow = 0x2;
constexpr int kGrate = 0x8;
constexpr int kOpaque = 0x80;
constexpr int kIgnoreNodrawOpaque = 0x2000;
constexpr int kMoveable = 0x4000;
constexpr int kMaskSolidBrushOnly = kSolid | kMoveable | kWindow | kGrate;
constexpr int kMaskOpaque = kSolid | kMoveable | kOpaque;
constexpr int kMaskVisible = kMaskOpaque | kIgnoreNodrawOpaque;
}  // namespace contents

// The brush mask of a director::Mask.
int ContentsMask(Mask mask);

class BspWorld : public World {
public:
	// Without props, traces see the world model only; with them, every
	// trace is clipped against the props after the world. An error when the
	// displacements reach into more than limits::kDispLeafEntries leaves
	// together or memory runs out.
	static Result<BspWorld> Build(const BspFile &file, std::unique_ptr<PropCollision> props = nullptr);

	Trace TraceRay(Vec3 start, Vec3 end, Mask mask) const override;
	Trace TraceHull(Vec3 start, Vec3 end, Vec3 mins, Vec3 maxs, Mask mask) const override;
	// The point's leaf has no cluster: it lies in solid or the void outside.
	bool PointOutsideWorld(Vec3 point) const override;

	size_t BrushCount() const { return brushes_.size(); }
	size_t DisplacementCount() const { return displacements_.size(); }
	// The static props traces see, or null when the world has none.
	const PropCollision *Props() const { return props_.get(); }

private:
	// A brush of six axial sides, kept as its box.
	struct BoxBrush {
		Vec3 mins, maxs;
	};
	struct CollisionBrush {
		int contents = 0;
		int firstSide = 0;
		int numSides = 0;
		int box = -1;  // index into boxBrushes_, or -1 for a brush of sides
		bool hasNodrawSide = false;
	};
	struct CollisionSide {
		int plane = 0;
		bool isBevel = false;
	};
	struct CollisionLeaf {
		int contents = 0;
		int cluster = 0;
		int firstLeafBrush = 0;
		int numLeafBrushes = 0;
		int firstDisp = 0;
		int dispCount = 0;
	};
	// Where a segment meets one brush.
	struct BrushClip {
		bool startsOutside = false;
		bool getsOut = false;
		bool meets = false;  // the segment is inside between entering and leaving
		float enter = 0.0f;
		float leave = 1.0f;
		Vec3 normal;
		float dist = 0.0f;
	};
	struct TraceState;

	BspWorld() = default;
	// Build without catching what the allocations throw.
	static Result<BspWorld> Assemble(const BspFile &file, std::unique_ptr<PropCollision> props);
	void BuildDisplacements(const BspFile &file);
	// False when the leaves' lists would pass limits::kDispLeafEntries.
	bool ListDisplacementsInLeaves(int headNode);

	detail::TraceResult Run(const detail::Sweep &sweep, Vec3 startOffset, int mask) const;
	void SweepNode(TraceState &state, int node, float fromFraction, float toFraction, Vec3 from, Vec3 to) const;
	void SweepLeaf(TraceState &state, int leafIndex) const;
	bool IsIgnored(const CollisionBrush &brush, int mask) const;
	void ClipToBrush(TraceState &state, const CollisionBrush &brush) const;
	bool ClipToSides(const detail::Sweep &sweep, const CollisionBrush &brush, BrushClip &clip) const;
	bool ClipToBox(const detail::Sweep &sweep, const BoxBrush &box, BrushClip &clip) const;
	void SweepDisplacements(TraceState &state, const CollisionLeaf &leaf) const;
	void TestPosition(TraceState &state) const;
	void CollectLeaves(int node, Vec3 mins, Vec3 maxs, std::vector<int> &leaves) const;
	void TestInLeaf(TraceState &state, int leafIndex) const;
	bool BrushHoldsBox(const CollisionBrush &brush, const detail::Sweep &sweep) const;
	int PointLeaf(Vec3 point) const;

	int headNode_ = 0;
	std::vector<detail::CollisionPlane> planes_;
	std::vector<Node> nodes_;
	std::vector<CollisionLeaf> leaves_;
	std::vector<uint16_t> leafBrushes_;
	std::vector<CollisionBrush> brushes_;
	std::vector<CollisionSide> sides_;
	std::vector<BoxBrush> boxBrushes_;
	std::vector<detail::Displacement> displacements_;
	std::vector<uint16_t> dispList_;  // the displacements of each leaf, by index into displacements_
	std::unique_ptr<PropCollision> props_;
};

}  // namespace director::bsp
