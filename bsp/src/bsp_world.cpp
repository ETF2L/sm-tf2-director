// Copyright 2026 ETF2L Contributors, Dave
// Portions Copyright (C) 1997-2001 Id Software, Inc. (Quake 2, qcommon/cmodel.c),
// licensed under the GNU General Public License, version 2 or later.
//
// The BSP world's traces (see bsp_world.h for the sources).
#include "director/bsp/bsp_world.h"

#include <cfloat>
#include <cmath>
#include <cstdint>
#include <exception>
#include <string>
#include <utility>

namespace director::bsp {

namespace {

using detail::CollisionPlane;
using detail::ConvexClip;
using detail::kDistEpsilon;
using detail::kDispDistEpsilon;
using detail::Sweep;
using detail::TraceResult;

constexpr int kSurfNodraw = 0x80;  // SURF_NODRAW of public/bspflags.h
// A trace that does not move tests the leaves within this of its box.
constexpr float kPositionTestMargin = 1.0f;

float AbsDot(Vec3 a, Vec3 b) { return std::fabs(a.x * b.x) + std::fabs(a.y * b.y) + std::fabs(a.z * b.z); }

Vec3 Lerp(Vec3 from, Vec3 to, float t) { return from + (to - from) * t; }

float Clamp01(float value) { return value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value); }

float Smaller(float a, float b) { return a < b ? a : b; }
float Larger(float a, float b) { return a > b ? a : b; }

Vec3 InverseDelta(Vec3 delta) {
	Vec3 inverse;
	for (int axis = 0; axis < 3; axis++) {
		inverse[axis] = delta[axis] != 0.0f ? 1.0f / delta[axis] : FLT_MAX;
	}
	return inverse;
}

// Quake 2's BoxOnPlaneSide: 1 in front, 2 behind, 3 across.
int BoxOnPlaneSide(Vec3 mins, Vec3 maxs, const CollisionPlane &plane) {
	if (plane.type < 3) {
		if (plane.dist <= mins[plane.type]) return 1;
		if (plane.dist >= maxs[plane.type]) return 2;
		return 3;
	}
	Vec3 front, back;  // the corners furthest along and against the normal
	for (int axis = 0; axis < 3; axis++) {
		bool isNegative = (plane.signBits & (1 << axis)) != 0;
		front[axis] = isNegative ? mins[axis] : maxs[axis];
		back[axis] = isNegative ? maxs[axis] : mins[axis];
	}
	int sides = 0;
	if (Dot(plane.normal, front) >= plane.dist) sides = 1;
	if (Dot(plane.normal, back) < plane.dist) sides |= 2;
	return sides;
}

// The slab test (Kay and Kajiya, 1986) of the segment from a start along
// delta, t from 0 to 1, against a box given by its sides' offsets from the
// start. An axis whose slab the segment neither enters nor leaves bounds
// nothing; tolerance widens the box for the entry and exit only.
struct SlabTest {
	bool misses = false;
	bool startsOutside = false;
	bool crosses[3] = {false, false, false};
	float enter = 0.0f;
	float exit = 1.0f;

	SlabTest(const float (&low)[3], const float (&high)[3], Vec3 delta, Vec3 invDelta, float tolerance) {
		float latestEnter = -FLT_MAX, earliestExit = FLT_MAX;
		for (int axis = 0; axis < 3; axis++) {
			bool startsBelow = 0.0f < low[axis], endsBelow = delta[axis] < low[axis];
			bool startsAbove = 0.0f > high[axis], endsAbove = delta[axis] > high[axis];
			if ((startsBelow && endsBelow) || (startsAbove && endsAbove)) {
				misses = true;
				return;
			}
			startsOutside = startsOutside || startsBelow || startsAbove;
			crosses[axis] = startsBelow != endsBelow || startsAbove != endsAbove;
			if (!crosses[axis]) {
				continue;
			}
			float toLow = (low[axis] - tolerance) * invDelta[axis];
			float toHigh = (high[axis] + tolerance) * invDelta[axis];
			latestEnter = Larger(latestEnter, Smaller(toLow, toHigh));
			earliestExit = Smaller(earliestExit, Larger(toLow, toHigh));
		}
		exit = Smaller(earliestExit, 1.0f);
		enter = Larger(latestEnter, 0.0f);
		misses = enter > exit;
	}
};

Trace ToTrace(const TraceResult &result) {
	Trace trace;
	trace.hit = result.fraction < 1.0f || result.allSolid || result.startSolid;
	trace.fraction = result.fraction;
	trace.end = result.endPos;
	trace.normal = result.planeNormal;
	return trace;
}

void MarkAllSolid(TraceResult &trace, int contents) {
	trace.startSolid = trace.allSolid = true;
	trace.fraction = 0.0f;
	trace.fractionLeftSolid = 1.0f;
	trace.contents = contents;
}

}  // namespace

// The state of one trace.
struct BspWorld::TraceState {
	TraceState(const Sweep &sweep, int mask, size_t brushCount, size_t dispCount)
	    : sweep(sweep), mask(mask), brushVisits(brushCount), dispVisits(dispCount) {}

	Sweep sweep;
	int mask;
	TraceResult trace;
	bool isDisplacementHit = false;  // the nearest hit so far is a displacement's
	detail::VisitSet brushVisits;
	detail::VisitSet dispVisits;
};

// The displacements of a leaf are listed by 16 bit indices.
static_assert(limits::kDispInfos <= size_t{UINT16_MAX} + 1, "a displacement index must fit in 16 bits");

int ContentsMask(Mask mask) {
	return mask == Mask::Visible ? contents::kMaskVisible : contents::kMaskSolidBrushOnly;
}

Result<BspWorld> BspWorld::Build(const BspFile &file, std::unique_ptr<PropCollision> props) {
	try {
		return Assemble(file, std::move(props));
	} catch (const std::exception &error) {
		return {nullptr, std::string("cannot build the world: ") + error.what()};
	}
}

Result<BspWorld> BspWorld::Assemble(const BspFile &file, std::unique_ptr<PropCollision> props) {
	std::unique_ptr<BspWorld> world(new BspWorld());
	world->props_ = std::move(props);
	world->headNode_ = file.models[0].headNode;

	world->planes_.reserve(file.planes.size());
	for (const Plane &plane : file.planes) {
		CollisionPlane collisionPlane;
		collisionPlane.normal = plane.normal;
		collisionPlane.dist = plane.dist;
		collisionPlane.type = plane.type;
		for (int axis = 0; axis < 3; axis++) {
			if (plane.normal[axis] < 0.0f) collisionPlane.signBits |= 1 << axis;
		}
		world->planes_.push_back(collisionPlane);
	}
	world->nodes_ = file.nodes;
	world->leafBrushes_ = file.leafBrushes;

	world->leaves_.reserve(file.leaves.size());
	for (const Leaf &leaf : file.leaves) {
		world->leaves_.push_back({leaf.contents, leaf.cluster, leaf.firstLeafBrush, leaf.numLeafBrushes, 0, 0});
	}

	auto isNodraw = [&](int texinfo) { return texinfo >= 0 && (file.texinfos[size_t(texinfo)].flags & kSurfNodraw) != 0; };
	world->brushes_.reserve(file.brushes.size());
	for (const Brush &brush : file.brushes) {
		CollisionBrush collisionBrush;
		collisionBrush.contents = brush.contents;
		// A box: six axial sides, one facing each way along each axis (an
		// axial plane's normal is exactly +1 or -1 on its axis, BspFile::Parse
		// makes sure).
		int facings = 0;
		bool isAxial = true;
		for (int i = 0; i < brush.numSides; i++) {
			const BrushSide &side = file.brushSides[size_t(brush.firstSide + i)];
			const CollisionPlane &plane = world->planes_[side.plane];
			isAxial = isAxial && plane.type <= 2;
			if (plane.type <= 2) facings |= 1 << (plane.type * 2 + (plane.normal[plane.type] < 0.0f ? 1 : 0));
			collisionBrush.hasNodrawSide = collisionBrush.hasNodrawSide || isNodraw(side.texinfo);
		}
		if (brush.numSides == 6 && isAxial && facings == 0x3f) {
			BoxBrush box;
			for (int i = 0; i < 6; i++) {
				const CollisionPlane &plane = world->planes_[file.brushSides[size_t(brush.firstSide + i)].plane];
				int axis = plane.type;
				if (plane.normal[axis] == 1.0f) box.maxs[axis] = plane.dist;
				if (plane.normal[axis] == -1.0f) box.mins[axis] = -plane.dist;
			}
			collisionBrush.box = int(world->boxBrushes_.size());
			world->boxBrushes_.push_back(box);
		} else {
			collisionBrush.firstSide = int(world->sides_.size());
			collisionBrush.numSides = brush.numSides;
			for (int i = 0; i < brush.numSides; i++) {
				const BrushSide &side = file.brushSides[size_t(brush.firstSide + i)];
				world->sides_.push_back({side.plane, side.bevel});
			}
		}
		world->brushes_.push_back(collisionBrush);
	}

	world->BuildDisplacements(file);
	if (!world->ListDisplacementsInLeaves(world->headNode_)) {
		return {nullptr, "the displacements reach into more than " + std::to_string(limits::kDispLeafEntries) +
		                     " leaves together"};
	}
	return {std::move(world), ""};
}

void BspWorld::BuildDisplacements(const BspFile &file) {
	for (const detail::DispSource &source : detail::DisplacementSourcesOf(file)) {
		displacements_.emplace_back(source);
	}
}

// Every leaf lists the displacements whose bounds reach into it, in
// displacement order. The (leaf, displacement) entries are counted as they
// are found, so the lists never take more than limits::kDispLeafEntries.
bool BspWorld::ListDisplacementsInLeaves(int headNode) {
	struct Entry {
		int leaf;
		uint16_t disp;
	};
	std::vector<Entry> entries;
	std::vector<int> leaves;
	for (size_t disp = 0; disp < displacements_.size(); disp++) {
		leaves.clear();
		CollectLeaves(headNode, displacements_[disp].Mins(), displacements_[disp].Maxs(), leaves);
		if (leaves.size() > limits::kDispLeafEntries - entries.size()) {
			return false;
		}
		for (int leaf : leaves) {
			entries.push_back({leaf, uint16_t(disp)});
		}
	}
	// Each leaf's list where the lists before it end, filled in entry
	// (displacement) order.
	for (const Entry &entry : entries) {
		leaves_[size_t(entry.leaf)].dispCount++;
	}
	int firstDisp = 0;
	for (CollisionLeaf &leaf : leaves_) {
		leaf.firstDisp = firstDisp;
		firstDisp += leaf.dispCount;
	}
	dispList_.resize(entries.size());
	std::vector<int> filled(leaves_.size(), 0);
	for (const Entry &entry : entries) {
		const CollisionLeaf &leaf = leaves_[size_t(entry.leaf)];
		dispList_[size_t(leaf.firstDisp + filled[size_t(entry.leaf)]++)] = entry.disp;
	}
	return true;
}

// The leaves a box reaches into (Quake 2's CM_BoxLeafnums); the tree's
// depth bounds its recursion as it bounds SweepNode's.
void BspWorld::CollectLeaves(int node, Vec3 mins, Vec3 maxs, std::vector<int> &leaves) const {
	while (node >= 0) {
		const Node &tree = nodes_[size_t(node)];
		int sides = BoxOnPlaneSide(mins, maxs, planes_[size_t(tree.plane)]);
		if (sides == 3) {
			CollectLeaves(tree.children[0], mins, maxs, leaves);
			node = tree.children[1];
		} else {
			node = sides == 1 ? tree.children[0] : tree.children[1];
		}
	}
	leaves.push_back(-1 - node);
}

// Ray_t::Init of public/cmodel.h for a ray.
Trace BspWorld::TraceRay(Vec3 start, Vec3 end, Mask mask) const {
	Sweep sweep;
	sweep.start = start;
	sweep.delta = end - start;
	return ToTrace(Run(sweep, Vec3{}, ContentsMask(mask)));
}

// Ray_t::Init of public/cmodel.h for a box: the sweep runs from the box's
// center.
Trace BspWorld::TraceHull(Vec3 start, Vec3 end, Vec3 mins, Vec3 maxs, Mask mask) const {
	Sweep sweep;
	sweep.delta = end - start;
	sweep.extents = (maxs - mins) * 0.5f;
	sweep.isPoint = Dot(sweep.extents, sweep.extents) < 1e-6;
	Vec3 centerOffset = (mins + maxs) * 0.5f;
	sweep.start = start + centerOffset;
	return ToTrace(Run(sweep, centerOffset * -1.0f, ContentsMask(mask)));
}

bool BspWorld::PointOutsideWorld(Vec3 point) const { return leaves_[size_t(PointLeaf(point))].cluster == -1; }

// Quake 2's CM_PointLeafnum.
int BspWorld::PointLeaf(Vec3 point) const {
	int node = headNode_;
	while (node >= 0) {
		const Node &tree = nodes_[size_t(node)];
		const CollisionPlane &plane = planes_[size_t(tree.plane)];
		float d = plane.type < 3 ? point[plane.type] - plane.dist : Dot(plane.normal, point) - plane.dist;
		node = d < 0.0f ? tree.children[1] : tree.children[0];
	}
	return -1 - node;
}

// The trace of a sweep (Quake 2's CM_BoxTrace), then the props, and its end
// from the box's own start, startOffset from the sweep's.
TraceResult BspWorld::Run(const Sweep &given, Vec3 startOffset, int mask) const {
	Sweep sweep = given;
	sweep.end = sweep.start + sweep.delta;
	sweep.invDelta = InverseDelta(sweep.delta);
	TraceState state(sweep, mask, brushes_.size(), displacements_.size());
	if (Dot(sweep.delta, sweep.delta) != 0.0f) {
		SweepNode(state, headNode_, 0.0f, 1.0f, sweep.start, sweep.end);
	} else {
		TestPosition(state);
	}

	TraceResult &trace = state.trace;
	if (props_ && !trace.allSolid) {
		props_->Clip({sweep.start, sweep.delta, sweep.extents, sweep.isPoint}, trace);
	}

	Vec3 start = sweep.start + startOffset;
	trace.endPos = trace.fraction == 1.0f ? start + sweep.delta : start + sweep.delta * trace.fraction;
	if (trace.fractionLeftSolid == 1.0f) {
		trace.startSolid = trace.allSolid = true;
		trace.fraction = 0.0f;
		trace.endPos = start;
	}
	return trace;
}

// Quake 2's CM_RecursiveHullCheck: the part of the segment from `from` (at
// fromFraction of the trace) to `to` goes down the tree. A node whose plane
// it crosses, the box's extent along the normal counted as touching both
// sides, splits it: the near side gets it up to DIST_EPSILON past where the
// box leaves the near half space, the far side from DIST_EPSILON before
// where it reaches the far one. Quake 2 pulls the near part back by
// DIST_EPSILON when the segment runs toward the plane's back; this walks
// both sides that far.
//
// Each call goes at least one node further down, so the tree's depth limit
// (limits::kTreeDepth, which BspFile::Parse enforces) bounds the recursion:
// at most 1024 frames of 176 bytes in the release build, 336 bytes without
// optimization under ASan, about 0.2 and 0.35 MB, far inside a thread's
// default stack on Linux (the 8 MB stack limit, or 2 MB without one).
void BspWorld::SweepNode(TraceState &state, int node, float fromFraction, float toFraction, Vec3 from, Vec3 to) const {
	if (state.trace.fraction <= fromFraction) {
		return;  // something nearer was hit
	}
	float t1 = 0.0f, t2 = 0.0f, offset = 0.0f;
	while (node >= 0) {
		const CollisionPlane &plane = planes_[size_t(nodes_[size_t(node)].plane)];
		if (plane.type < 3) {
			t1 = from[plane.type] - plane.dist;
			t2 = to[plane.type] - plane.dist;
			offset = state.sweep.extents[plane.type];
		} else {
			t1 = Dot(plane.normal, from) - plane.dist;
			t2 = Dot(plane.normal, to) - plane.dist;
			offset = state.sweep.isPoint ? 0.0f : AbsDot(state.sweep.extents, plane.normal);
		}
		if (t1 > offset && t2 > offset) {
			node = nodes_[size_t(node)].children[0];
		} else if (t1 < -offset && t2 < -offset) {
			node = nodes_[size_t(node)].children[1];
		} else {
			break;
		}
	}
	if (node < 0) {
		SweepLeaf(state, -1 - node);
		return;
	}

	// DIST_EPSILON is a double, so the fractions are computed in double from
	// the float distances (as Quake 2's C does).
	int nearSide = 0;
	float nearFraction = 1.0f, farFraction = 0.0f;
	if (t1 < t2) {
		float inverse = float(1.0 / double(t1 - t2));
		nearSide = 1;
		farFraction = float((double(t1 + offset) + kDistEpsilon) * double(inverse));
		nearFraction = float((double(t1 - offset) - kDistEpsilon) * double(inverse));
	} else if (t1 > t2) {
		float inverse = float(1.0 / double(t1 - t2));
		farFraction = float((double(t1 - offset) - kDistEpsilon) * double(inverse));
		nearFraction = float((double(t1 + offset) + kDistEpsilon) * double(inverse));
	}
	const Node &tree = nodes_[size_t(node)];

	nearFraction = Clamp01(nearFraction);
	float middle = fromFraction + (toFraction - fromFraction) * nearFraction;
	SweepNode(state, tree.children[nearSide], fromFraction, middle, from, Lerp(from, to, nearFraction));

	farFraction = Clamp01(farFraction);
	middle = fromFraction + (toFraction - fromFraction) * farFraction;
	SweepNode(state, tree.children[nearSide ^ 1], middle, toFraction, Lerp(from, to, farFraction), to);
}

// Quake 2's CM_TraceToLeaf: the leaf's brushes, each once per trace, then
// its displacements.
void BspWorld::SweepLeaf(TraceState &state, int leafIndex) const {
	const CollisionLeaf &leaf = leaves_[size_t(leafIndex)];
	for (int i = 0; i < leaf.numLeafBrushes; i++) {
		uint16_t brushIndex = leafBrushes_[size_t(leaf.firstLeafBrush + i)];
		if (!state.brushVisits.Visit(brushIndex)) {
			continue;
		}
		const CollisionBrush &brush = brushes_[brushIndex];
		if (IsIgnored(brush, state.mask)) {
			continue;
		}
		ClipToBrush(state, brush);
		if (state.trace.fraction == 0.0f) {
			return;
		}
	}
	if (state.trace.startSolid || leaf.dispCount == 0) {
		return;
	}
	SweepDisplacements(state, leaf);
}

// Whether the mask leaves the brush out: it has none of the mask's
// contents, or (CONTENTS_IGNORE_NODRAW_OPAQUE of public/bspflags.h: "ignore
// CONTENTS_OPAQUE on surfaces that have SURF_NODRAW") only CONTENTS_OPAQUE
// on a brush with a nodraw side.
bool BspWorld::IsIgnored(const CollisionBrush &brush, int mask) const {
	int relevant = brush.contents & mask;
	if ((mask & contents::kIgnoreNodrawOpaque) != 0 && brush.hasNodrawSide) {
		relevant &= ~contents::kOpaque;
	}
	return relevant == 0;
}

// Quake 2's CM_ClipBoxToBrush, with fractionleftsolid (public/gametrace.h):
// a trace starting in a brush it gets out of keeps going, remembering where
// it left the solid, and a hit before that is no hit. A ray entering a brush
// before it has left the solid it started in has not left it.
void BspWorld::ClipToBrush(TraceState &state, const CollisionBrush &brush) const {
	BrushClip clip;
	bool isTouched = brush.box >= 0 ? ClipToBox(state.sweep, boxBrushes_[size_t(brush.box)], clip)
	                                : ClipToSides(state.sweep, brush, clip);
	if (!isTouched) {
		return;
	}
	TraceResult &trace = state.trace;
	bool startsOutside = clip.startsOutside && !(state.sweep.isPoint && trace.fractionLeftSolid > clip.enter);
	if (!startsOutside) {
		if (!clip.getsOut) {
			MarkAllSolid(trace, brush.contents);
			return;
		}
		trace.startSolid = true;
		trace.contents = brush.contents;
		if (clip.leave < 1.0f && clip.leave > trace.fractionLeftSolid) {
			trace.fractionLeftSolid = clip.leave;
			if (trace.fraction <= clip.leave) {
				trace.fraction = 1.0f;
			}
		}
		return;
	}
	if (!clip.meets || !(clip.enter < trace.fraction)) {
		return;
	}
	trace.fraction = clip.enter;
	trace.planeNormal = clip.normal;
	trace.planeDist = clip.dist;
	trace.contents = brush.contents;
	state.isDisplacementHit = false;
}

// A brush of sides: each pushed out by the box's extent along its normal.
// Rays skip the bevel sides (dbrushside_t's bevel), which only bound the
// pushed out brush at its edges.
bool BspWorld::ClipToSides(const Sweep &sweep, const CollisionBrush &brush, BrushClip &clip) const {
	if (brush.numSides == 0) {
		return false;
	}
	ConvexClip convex;
	for (int i = 0; i < brush.numSides; i++) {
		const CollisionSide &side = sides_[size_t(brush.firstSide + i)];
		if (sweep.isPoint && side.isBevel) {
			continue;
		}
		const CollisionPlane &plane = planes_[size_t(side.plane)];
		float dist = sweep.isPoint ? plane.dist : plane.dist + AbsDot(plane.normal, sweep.extents);
		float startDist = Dot(sweep.start, plane.normal) - dist;
		float endDist = Dot(sweep.end, plane.normal) - dist;
		if (!convex.Cross(startDist, endDist, side.plane)) {
			return false;
		}
	}
	clip.startsOutside = convex.StartsOutside();
	clip.getsOut = convex.GetsOut();
	clip.meets = convex.Meets();
	clip.enter = convex.Enter();
	clip.leave = convex.Leave();
	if (convex.EnterPlane() >= 0) {
		clip.normal = planes_[size_t(convex.EnterPlane())].normal;
		clip.dist = planes_[size_t(convex.EnterPlane())].dist;
	}
	return true;
}

// An axial box brush grown by the box's extents: a slab test for whether
// the segment meets it, then one with the box grown by DIST_EPSILON more for
// where it enters, through which face, and where it leaves. On a tie the
// later axis' face is the one entered.
bool BspWorld::ClipToBox(const Sweep &sweep, const BoxBrush &box, BrushClip &clip) const {
	float low[3], high[3];
	for (int axis = 0; axis < 3; axis++) {
		low[axis] = (box.mins[axis] - sweep.start[axis]) - sweep.extents[axis];
		high[axis] = (box.maxs[axis] - sweep.start[axis]) + sweep.extents[axis];
	}
	SlabTest meeting(low, high, sweep.delta, sweep.invDelta, 0.0f);
	if (meeting.misses) {
		return false;
	}

	const float epsilon = float(kDistEpsilon);
	float enter = -FLT_MAX, exit = FLT_MAX;
	int enteredAxis = 0;
	bool entersMax = false;
	for (int axis = 0; axis < 3; axis++) {
		if (!meeting.crosses[axis]) {
			continue;
		}
		float toLow = (low[axis] - epsilon) * sweep.invDelta[axis];
		float toHigh = (high[axis] + epsilon) * sweep.invDelta[axis];
		float entry = Smaller(toLow, toHigh);
		if (entry >= enter) {
			enter = entry;
			enteredAxis = axis;
			entersMax = !(toLow <= toHigh);
		}
		exit = Smaller(exit, Larger(toLow, toHigh));
	}
	exit = Smaller(exit, 1.0f);
	enter = Larger(enter, 0.0f);
	if (enter > exit) {
		return false;
	}

	clip.startsOutside = meeting.startsOutside;
	clip.getsOut = exit < 1.0f;
	clip.meets = true;
	clip.enter = enter;
	clip.leave = exit;
	clip.normal = Vec3{};
	clip.normal[enteredAxis] = entersMax ? 1.0f : -1.0f;
	clip.dist = entersMax ? box.maxs[enteredAxis] : -box.mins[enteredAxis];
	return true;
}

// The leaf's displacements, each once per trace, whose bounds the sweep
// passes: rays against their front faces, boxes against their volumes.
void BspWorld::SweepDisplacements(TraceState &state, const CollisionLeaf &leaf) const {
	const Sweep &sweep = state.sweep;
	for (int i = 0; i < leaf.dispCount; i++) {
		uint16_t dispIndex = dispList_[size_t(leaf.firstDisp + i)];
		const detail::Displacement &disp = displacements_[dispIndex];
		if ((disp.Contents() & state.mask) == 0 || !state.dispVisits.Visit(dispIndex)) {
			continue;
		}
		float low[3], high[3];
		for (int axis = 0; axis < 3; axis++) {
			low[axis] = (disp.Mins()[axis] - sweep.extents[axis]) - sweep.start[axis];
			high[axis] = (disp.Maxs()[axis] + sweep.extents[axis]) - sweep.start[axis];
		}
		if (SlabTest(low, high, sweep.delta, sweep.invDelta, kDispDistEpsilon).misses) {
			continue;
		}
		bool isHit = sweep.isPoint ? disp.TraceRay(sweep, state.trace) : disp.SweepBox(sweep, state.trace);
		if (isHit) {
			state.isDisplacementHit = true;
			state.trace.contents = disp.Contents();
		}
		if (state.trace.fraction == 0.0f) {
			return;
		}
	}
}

// Quake 2's position test for a trace that does not move: the brushes and
// displacements of every leaf near its box, solid when one holds or
// overlaps the box, and solid as well when every one of those leaves is.
void BspWorld::TestPosition(TraceState &state) const {
	Vec3 reach = state.sweep.extents + Vec3{kPositionTestMargin, kPositionTestMargin, kPositionTestMargin};
	std::vector<int> leaves;
	CollectLeaves(headNode_, state.sweep.start - reach, state.sweep.start + reach, leaves);
	bool hasOpenLeaf = false;
	for (int leaf : leaves) {
		hasOpenLeaf = hasOpenLeaf || (leaves_[size_t(leaf)].contents & contents::kSolid) == 0;
		TestInLeaf(state, leaf);
		if (state.trace.allSolid) {
			return;
		}
	}
	if (!hasOpenLeaf) {
		MarkAllSolid(state.trace, contents::kSolid);
	}
}

// Quake 2's CM_TestInLeaf, with displacements overlapping a box. As there,
// every brush with contents of the mask counts, nodraw or not.
void BspWorld::TestInLeaf(TraceState &state, int leafIndex) const {
	const CollisionLeaf &leaf = leaves_[size_t(leafIndex)];
	for (int i = 0; i < leaf.numLeafBrushes; i++) {
		uint16_t brushIndex = leafBrushes_[size_t(leaf.firstLeafBrush + i)];
		if (!state.brushVisits.Visit(brushIndex)) {
			continue;
		}
		const CollisionBrush &brush = brushes_[brushIndex];
		if ((brush.contents & state.mask) != 0 && BrushHoldsBox(brush, state.sweep)) {
			MarkAllSolid(state.trace, brush.contents);
			return;
		}
	}
	if (state.sweep.isPoint) {
		return;
	}
	Vec3 absMins = state.sweep.start - state.sweep.extents;
	Vec3 absMaxs = state.sweep.start + state.sweep.extents;
	for (int i = 0; i < leaf.dispCount; i++) {
		uint16_t dispIndex = dispList_[size_t(leaf.firstDisp + i)];
		const detail::Displacement &disp = displacements_[dispIndex];
		if ((disp.Contents() & state.mask) == 0 || !state.dispVisits.Visit(dispIndex)) {
			continue;
		}
		bool isApart = false;
		for (int axis = 0; axis < 3; axis++) {
			isApart = isApart || absMins[axis] > disp.Maxs()[axis] || disp.Mins()[axis] > absMaxs[axis];
		}
		if (!isApart && disp.OverlapsBox(absMins, absMaxs)) {
			MarkAllSolid(state.trace, disp.Contents());
			return;
		}
	}
}

// Quake 2's CM_TestBoxInBrush: the box lies behind every side, bevels
// included; for an axial box brush, the boxes overlap.
bool BspWorld::BrushHoldsBox(const CollisionBrush &brush, const Sweep &sweep) const {
	if (brush.box >= 0) {
		const BoxBrush &box = boxBrushes_[size_t(brush.box)];
		for (int axis = 0; axis < 3; axis++) {
			float low = sweep.start[axis] - sweep.extents[axis];
			float high = sweep.start[axis] + sweep.extents[axis];
			if (low > box.maxs[axis] || high < box.mins[axis]) {
				return false;
			}
		}
		return true;
	}
	if (brush.numSides == 0) {
		return false;
	}
	for (int i = 0; i < brush.numSides; i++) {
		const CollisionPlane &plane = planes_[size_t(sides_[size_t(brush.firstSide + i)].plane)];
		Vec3 nearestCorner;  // of the box, against the normal
		for (int axis = 0; axis < 3; axis++) {
			nearestCorner[axis] = plane.normal[axis] < 0.0f ? sweep.extents[axis] : -sweep.extents[axis];
		}
		float dist = plane.dist - Dot(nearestCorner, plane.normal);
		if (Dot(sweep.start, plane.normal) - dist > 0.0f) {
			return false;
		}
	}
	return true;
}

}  // namespace director::bsp
