// Copyright 2026 ETF2L Contributors, Dave
// Portions Copyright (C) 1997-2001 Id Software, Inc. (Quake 2, qcommon/cmodel.c),
// licensed under the GNU General Public License, version 2 or later.
//
// What the BSP world, its displacements and the static props share while
// they trace: the epsilons, the swept box, the result being built and the
// clip of a segment against a convex volume. One result and one sweep exist
// per trace, so traces share nothing and may run on several threads.
#pragma once

#include <cstdint>
#include <vector>

#include "director/math.h"

namespace director::bsp::detail {

// DIST_EPSILON of public/coordsize.h, and of Quake 2's qcommon/cmodel.c:
// how far short of a surface a trace stops. In both it is the double literal
// (0.03125), so the expressions it appears in are computed in double and
// stored as float, which this keeps.
constexpr double kDistEpsilon = 0.03125;
// DISPCOLL_DIST_EPSILON of public/dispcoll_common.h, a float.
constexpr float kDispDistEpsilon = 0.03125f;

// cplane_t of public/mathlib/mathlib.h.
struct CollisionPlane {
	Vec3 normal;
	float dist = 0.0f;
	int type = 0;      // 0 to 2 axial along x, y or z
	int signBits = 0;  // bit per negative normal component
};

// The parts of a trace's result (CBaseTrace of public/trace.h, with
// fractionleftsolid of public/gametrace.h) the world fills.
struct TraceResult {
	float fraction = 1.0f;
	// Where the trace left the solid it started in: only valid with startSolid.
	float fractionLeftSolid = 0.0f;
	bool startSolid = false;
	bool allSolid = false;
	Vec3 planeNormal;
	float planeDist = 0.0f;
	int contents = 0;
	Vec3 endPos;
};

// A box (or a point) swept from start by delta, its center at start.
struct Sweep {
	Vec3 start;
	Vec3 end;  // start + delta
	Vec3 delta;
	Vec3 invDelta;  // 1 / delta per axis, FLT_MAX for a 0 component
	Vec3 extents;   // half the box's size, zero for a point
	bool isPoint = true;
};

// Marks each brush or displacement the first time a trace tests it, so one
// listed in several leaves is tested once.
class VisitSet {
public:
	explicit VisitSet(size_t count) : bits_((count + 63) / 64, 0) {}

	// True the first time an index is visited.
	bool Visit(size_t index) {
		uint64_t mask = uint64_t{1} << (index & 63);
		uint64_t &word = bits_[index >> 6];
		bool isFirst = (word & mask) == 0;
		word |= mask;
		return isFirst;
	}

private:
	std::vector<uint64_t> bits_;
};

// The clip of a segment against a convex volume given by its planes, the
// Cyrus-Beck test as Quake 2's CM_ClipBoxToBrush (qcommon/cmodel.c, GPL)
// runs it: each plane is given the signed distances of the segment's two
// ends from it, with the plane already pushed out by a box's extent along
// its normal. A segment with both ends in front of one plane misses the
// volume; otherwise it enters at the latest plane it crosses inward and
// leaves at the earliest one it crosses outward. The entry is pulled back
// by DIST_EPSILON (never before the start) and the exit pushed on by it, so
// a trace stops short of the surface.
class ConvexClip {
public:
	// False when the segment lies wholly in front of the plane: then it
	// misses the volume and the other planes need not be asked.
	bool Cross(float startDist, float endDist, int plane) {
		if (startDist > 0.0f) {
			startsOutside_ = true;
			if (endDist > 0.0f) {
				return false;
			}
			float pulledBack = float(double(startDist) - kDistEpsilon);
			float fraction = (pulledBack < 0.0f ? 0.0f : pulledBack) / (startDist - endDist);
			if (fraction > enter_) {
				enter_ = fraction;
				enterPlane_ = plane;
			}
			return true;
		}
		if (endDist <= 0.0f) {
			return true;  // behind the plane all the way
		}
		getsOut_ = true;
		float fraction = float((double(startDist) + kDistEpsilon) / double(startDist - endDist));
		if (fraction < leave_) {
			leave_ = fraction;
		}
		return true;
	}

	bool StartsOutside() const { return startsOutside_; }
	bool GetsOut() const { return getsOut_; }
	// Where the segment enters, 0 to 1; only valid when it starts outside.
	float Enter() const { return enter_; }
	// Where it leaves, 1 when it does not before its end.
	float Leave() const { return leave_; }
	// The plane it enters through, as given to Cross.
	int EnterPlane() const { return enterPlane_; }
	// Whether the segment is inside the volume between entering and leaving.
	bool Meets() const { return enter_ < leave_; }

private:
	float enter_ = -1.0f;
	float leave_ = 1.0f;
	int enterPlane_ = -1;
	bool startsOutside_ = false;
	bool getsOut_ = false;
};

}  // namespace director::bsp::detail
