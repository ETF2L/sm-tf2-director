// Copyright 2026 ETF2L Contributors, Dave
//
// What several rig programs share (internal): the heights on a player's body
// the planned rigs aim at, their line of sight, and the causal rigs' read of
// a point's owner.
#pragma once

#include <stdexcept>
#include <string>

#include "director/objective.h"
#include "director/rigs.h"
#include "director/world.h"

namespace director {

// A player's eyes and chest above their origin (the eyes as
// ReadRecordedSubject puts them).
constexpr float kEyeHeight = kRigViewHeight - 4.0f;
constexpr float kChestHeight = 40.0f;

// True if a ray from from to to meets nothing that blocks the view.
inline bool Sees(const World &world, Vec3 from, Vec3 to) {
	return !world.TraceRay(from, to, Mask::Visible).hit;
}

// objective.owners[point], which aborts the plugin's step for a point past
// MAX_CONTROL_POINTS. The objective store holds only points in range
// (ParseObjectiveSample), so this throws only for a map's point index of 8
// or more.
inline int OwnerOf(const ObjectiveSample &objective, int point) {
	if (point < 0 || point >= kMaxControlPoints) {
		throw std::out_of_range("objective owner of point " + std::to_string(point));
	}
	return objective.owners[point];
}

}  // namespace director
