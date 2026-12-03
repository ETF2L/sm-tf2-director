// Copyright 2026 ETF2L Contributors, Dave
//
// What the director asks of the map: traces against the world only, as the
// plugin's traces with Filter_WorldOnly and MASK_SOLID_BRUSHONLY, or
// MASK_VISIBLE for the map cameras' line of sight. A game server answers with
// the engine's traces, the lab with the map's BSP.
//
// Which answers may change while a map runs (IsStaticTrace): a hull trace and
// a SolidBrushOnly ray meet the world alone (the world's brushes,
// displacements and static props), which never moves, so their answer holds
// for the whole map. A Visible ray meets every entity that blocks the view as
// well (the engine traces it with a hit-all filter: doors, func_movelinear,
// toggled func_brush, prop_dynamic), whose answer can change from one moment
// to the next. A World must keep to this, and whoever keeps answers (the
// trace memo, trace_memo.h) keeps a Visible answer no longer than one
// director step.
#pragma once

#include "director/math.h"

namespace director {

// Which brushes stop a trace, as the plugin's masks.
enum class Mask {
	SolidBrushOnly,  // MASK_SOLID_BRUSHONLY: solid, window, grate and moveable brushes
	Visible,         // MASK_VISIBLE: what blocks a camera's sight
};

// True if a trace's answer cannot change while a map runs: every hull trace
// and a SolidBrushOnly ray, which meet the world alone; false for a Visible
// ray, which meets moving entities too.
constexpr bool IsStaticTrace(bool isHull, Mask mask) {
	return isHull || mask == Mask::SolidBrushOnly;
}

// Where a trace stopped.
struct Trace {
	bool hit = false;       // TR_DidHit
	float fraction = 1.0f;  // how far along it got, 0 to 1
	Vec3 end;               // TR_GetEndPosition: its end when it hit nothing
	Vec3 normal;            // TR_GetPlaneNormal, zero without a hit
};

class World {
public:
	virtual ~World() = default;
	// A ray from start to end: against the world alone for SolidBrushOnly,
	// against the world and the entities that block the view for Visible.
	virtual Trace TraceRay(Vec3 start, Vec3 end, Mask mask) const = 0;
	// An axis aligned box from mins to maxs around its center, swept from start
	// to end (TR_TraceHull).
	virtual Trace TraceHull(Vec3 start, Vec3 end, Vec3 mins, Vec3 maxs, Mask mask) const = 0;
	// Whether the point lies outside the map's sealed space (TR_PointOutsideWorld).
	virtual bool PointOutsideWorld(Vec3 point) const = 0;
};

// A world without geometry: every trace runs free. For tests of what does not
// depend on walls.
class OpenWorld : public World {
public:
	Trace TraceRay(Vec3, Vec3 end, Mask) const override { return Free(end); }
	Trace TraceHull(Vec3, Vec3 end, Vec3, Vec3, Mask) const override { return Free(end); }
	bool PointOutsideWorld(Vec3) const override { return false; }

private:
	static Trace Free(Vec3 end) {
		Trace trace;
		trace.end = end;
		return trace;
	}
};

}  // namespace director
