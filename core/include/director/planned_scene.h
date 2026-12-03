// Copyright 2026 ETF2L Contributors, Dave
//
// The planned rigs' indices and what a planned shot is about. One
// camera/look pair per rig type: the planned rigs come after the causal ones
// (kRigCount), one index per type, and the follow rig is planned only for
// the player on air.
#pragma once

#include <cstdint>

#include "director/map.h"
#include "director/math.h"
#include "director/rigs.h"

namespace director {

enum class PlannedRigType {
	Follow,   // over the shoulder of one player
	Wide,     // the wide rig's framing of the fight, planned
	Point,    // the point rig's framing of a control point, planned
	Rollout,  // a team's way to the point at a round's start, from ahead
	Jump,     // a blast jump from the side
	Push,     // a team's push onto a point
};

constexpr int kPlannedRigTypes = 6;
constexpr int kPlannedRigFirst = kRigCount;                      // 103
constexpr int kPlannedRigEnd = kPlannedRigFirst + kPlannedRigTypes;

constexpr int PlannedRigIndex(PlannedRigType type) { return kPlannedRigFirst + static_cast<int>(type); }
constexpr bool IsPlannedRig(int rig) { return rig >= kPlannedRigFirst && rig < kPlannedRigEnd; }
// The type of a planned rig index; the index must be one.
constexpr PlannedRigType PlannedRigTypeOf(int rig) { return static_cast<PlannedRigType>(rig - kPlannedRigFirst); }

// What a planned shot frames. Each type reads its own fields; the rest stay
// zero.
struct PlannedScene {
	PlannedRigType type = PlannedRigType::Follow;
	int subject = 0;        // follow: the player; rollout and push: the medic (0: the team's group); jump: the jumper
	int team = 0;           // rollout and push: the team shown
	int point = kNoPoint;   // point, rollout and push: the control point
	int startTick = 0;      // rollout: the round going live; jump: the takeoff; push: its start
	int endTick = 0;        // the scene is over: rollout, jump and push
	int eventTick = 0;      // jump: the hit, or the landing without one; rollout: the round start
	int target = 0;         // jump: the first player hit, 0 for the landing
	Vec3 place;             // rollout and push: the point's position; jump: the landing spot
	// Tells two scenes of the same rig and subject apart (rollout halves,
	// jumps, pushes); 0 for follow, wide and point. 64 bits: a rollout's
	// (twice its live tick and the half) and a push's (four times its start
	// and the team) go past the int range for the ticks a log may hold.
	int64_t key = 0;

	bool SameAs(const PlannedScene &other) const {
		return type == other.type && subject == other.subject && key == other.key;
	}
};

}  // namespace director
