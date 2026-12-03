// Copyright 2026 ETF2L Contributors, Dave
//
// Where a baked rig's entities are at any server tick, from the rig's poses
// of a replay output (its rig lines, every few ticks while the rig is on
// air). Between two poses one pose step apart the rig moves in a straight
// line; it holds still where the replay has no poses for it (off air), and
// a jump is a step, not a glide. A rig that comes back on air after a gap
// takes its first new pose a pre-roll ahead of it, so that a client which
// interpolates the entities behind the network has them in place when the
// cut reaches it. Every jump and pre-roll is a teleport: the entities'
// m_ubInterpolationFrame changes, and a client stops interpolating across.
#pragma once

#include <vector>

#include "director/math.h"

namespace lab {

// One rig line: where the camera is and the point it looks at, as the
// client's camera sees them (the entities stand a view height lower).
struct RigPose {
	int tick = 0;
	director::Vec3 origin;
	director::Vec3 look;
	bool jumped = false;
};

// The rig at a tick.
struct RigPlacement {
	director::Vec3 origin;
	director::Vec3 look;
	// The teleports up to the tick; the interpolation frame is this modulo 4.
	int teleports = 0;
};

class RigTrack {
public:
	// The poses in any order; at least one, never two of one tick (LabError).
	// Poses poseStepTicks apart (or less) are one move; a longer gap is off
	// air. preRollTicks is how far ahead of its first pose after a gap the
	// rig takes that pose.
	RigTrack(std::vector<RigPose> poses, int poseStepTicks, int preRollTicks);

	RigPlacement At(int tick) const;
	int FirstTick() const { return poses_.front().tick; }
	int LastTick() const { return poses_.back().tick; }
	const std::vector<RigPose> &Poses() const { return poses_; }

private:
	// The tick a pose after a gap is taken.
	int PreRollStart(size_t pose) const;
	bool IsGapBefore(size_t pose) const;

	std::vector<RigPose> poses_;
	std::vector<int> teleportTicks_;  // ascending
	int poseStepTicks_;
	int preRollTicks_;
};

}  // namespace lab
