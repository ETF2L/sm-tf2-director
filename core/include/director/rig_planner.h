// Copyright 2026 ETF2L Contributors, Dave
//
// The planner core of the planned rigs: a list of target poses (where the
// camera should be and what it should look at, one per pose tick) becomes a
// path the camera can fly, within its rig type's speed, acceleration and
// turn limits, its box (PlanTuning::HullOf its limits) clear of the world.
// Where a wall stands between the camera and its target, the path is routed
// around it through the free
// space; a flight longer than max_flight becomes a cut (a jump of the rig).
//
// The planner knows the targets ahead, so it follows their motion instead of
// trailing it: the camera's speed is the target's own plus a correction
// towards it, and the view turns after where the target will look.
#pragma once

#include <limits>
#include <vector>

#include "director/math.h"
#include "director/plan_tuning.h"
#include "director/rigs.h"

namespace director {

class FreeSpace;
class TraceMemo;
class World;

// One planned pose of a rig, at a server tick.
struct PlanPose {
	int tick = 0;
	Vec3 origin;
	Vec3 look;
	Vec3 velocity;     // of the camera, units per second
	Vec3 relativeVelocity;  // relative to the anchor, for rigs that ride with it
	Vec3 direction;    // the view, unit length
	float turnRate = 0.0f;  // degrees per second the view turns at
	bool jumped = false;
	RigJump cause = RigJump::None;
	// What the pose frames, from its target: the look point and the anchor;
	// hasTarget is false for a pose that holds the camera at an invalid target.
	bool hasTarget = false;
	Vec3 targetLook;
	Vec3 targetAnchor;
	// The causal rigs' meaning (RigSample::usable): it sees its subject and
	// is not inside geometry. PlanPath leaves it false; PlannedRigs sets it
	// when the pose is sent (PlannedRigs::TakeSentPoses).
	bool usable = false;
};

// Where a planned rig should be at one pose tick.
struct PlanTarget {
	bool valid = false;
	Vec3 origin;
	Vec3 look;
	// A point known free from which the camera's place is reached: the
	// subject's eyes, the look point of a world rig. A target is kept on its
	// side of the walls between the two.
	Vec3 anchor;
	// The camera should stay where it is (slowing down within its limits)
	// and only turn: its place lies behind a wall from the anchor.
	bool holdsPlace = false;
};

// Averages each valid target with the valid targets within halfWindow poses
// on both sides (origin and look), so the camera's target moves smoothly;
// the window shrinks at the ends to stay centered.
std::vector<PlanTarget> SmoothTargets(const std::vector<PlanTarget> &targets, int halfWindow);
// Pulls each valid target's origin back towards its anchor until the box
// flies clear from the anchor to it; a target that still does not fit (its
// anchor inside the world) moves to the nearest free place. A target the
// walls would pull in to under minReachShare of its distance holds the
// camera's place instead (a world rig's spot must not swoop onto its look).
// Targets are kept clear in order; past the first alwaysCount it stops once
// budget is spent (nullptr: never) and drops the rest.
void KeepTargetsClear(std::vector<PlanTarget> &targets, FreeSpace &space, const World &world, float hull,
                      float minReachShare, size_t alwaysCount = 0, const TraceMemo *budget = nullptr);

// The unit vector from rotated towards to by at most degrees.
Vec3 RotateTowards(Vec3 from, Vec3 to, float degrees);
// The angle between two unit vectors in degrees.
float DegreesBetween(Vec3 a, Vec3 b);

struct PathRequest {
	// The pose the path continues from: the last pose sent. Without one
	// (startsShot) the path starts at the first target with a jump.
	PlanPose start;
	bool startsShot = false;
	// One target per pose tick: targets[k] is for start.tick + k * poseTicks.
	std::vector<PlanTarget> targets;
	PlanLimits limits;
	float tickInterval = 0.015f;
	// The director step's trace budget (nullptr: none): once it is spent, the
	// path ends with the pose at or after alwaysUntilTick, and searches no
	// route around a wall any more (as if there were none).
	const TraceMemo *budget = nullptr;
	int alwaysUntilTick = 0;
	// The grid cells the path's route searches may expand altogether
	// (PlanTuning::stepRouteCells); once they are used up, the path searches
	// no route any more either.
	int routeCells = std::numeric_limits<int>::max();
};

// The planned poses, one per target: from start.tick when the path starts a
// shot, else from the target after the first (the first is the start pose's).
// A pose whose target is invalid holds the camera. A path that starts a shot
// starts at its first valid target, with a cut (RigJump::Start): the targets
// before it get no pose, as there is no camera yet to hold.
std::vector<PlanPose> PlanPath(const PathRequest &request, FreeSpace &space, const World &world,
                               const PlanTuning &tuning);

}  // namespace director
