// Copyright 2026 ETF2L Contributors, Dave
//
// The follow rig program (rig_follow.inc): over a player's right shoulder,
// rigidly with the player's position so it never trails a jump, the view
// turned smoothly after the player's aim and its place behind the player
// tilted with it, further back in the air, pulled in at once by walls and let
// out slowly, and pulling back and up from the body after a death.
#include "director/rig_math.h"
#include "director/rig_programs.h"

namespace director {

namespace {

// Over the right shoulder, slightly above the eyes.
constexpr float kFollowBack = 125.0f;
constexpr float kFollowRight = 32.0f;
constexpr float kFollowUp = 14.0f;
// In the air the camera falls further back, so a jump stays in the frame.
constexpr float kFollowAirBack = 175.0f;
constexpr float kFollowAirOmega = 2.5f;
constexpr float kFollowLookAhead = 600.0f;
constexpr float kFollowPitchShare = 0.6f;
// The camera's place behind the player tilts with this share of the rig's
// pitch, within these limits.
constexpr float kFollowOrbitPitchShare = 0.7f;
constexpr float kFollowOrbitPitchMin = -10.0f;
constexpr float kFollowOrbitPitchMax = 35.0f;
constexpr float kFollowDeathBack = 210.0f;
constexpr float kFollowDeathUp = 70.0f;
constexpr float kFollowDeathPitch = 20.0f;
constexpr float kFollowDeathPullSeconds = 2.5f;
constexpr float kFollowUsableAfterDeathSeconds = 3.0f;
constexpr float kFollowAngleOmega = 5.0f;
constexpr float kFollowReachOmega = 2.0f;

void StartFollowRig(RigState &rig, const RigSubject &subject) {
	rig.running = true;
	rig.jumped = true;
	rig.jumpCause = RigJump::Start;
	rig.deadSeconds = 0.0f;
	rig.anchor = subject.eye;
	rig.yaw = subject.angles[1];
	rig.pitch = subject.angles[0] * kFollowPitchShare;
	rig.yawRate = 0.0f;
	rig.pitchRate = 0.0f;
	rig.reach = 1.0f;
	rig.reachRate = 0.0f;
	rig.distance = subject.onGround ? kFollowBack : kFollowAirBack;
	rig.distanceRate = 0.0f;
}

// Where the follow camera wants to be without walls: over the right shoulder
// while the subject lives, pulling back and up from the body after a death.
Vec3 FollowDesiredOrigin(const RigState &rig) {
	float pull = rig.deadSeconds / kFollowDeathPullSeconds;
	if (pull > 1.0f) {
		pull = 1.0f;
	}
	pull = pull * pull * (3.0f - 2.0f * pull);

	float back = rig.distance + (kFollowDeathBack - rig.distance) * pull;
	float right = kFollowRight * (1.0f - pull);
	float up = kFollowUp + kFollowDeathUp * pull;

	// Behind the player along the view, tilted with it: looking down moves the
	// camera up behind the player, so the player stays in the frame together
	// with what they aim at below.
	float orbitPitch = RigClamp(rig.pitch * kFollowOrbitPitchShare, kFollowOrbitPitchMin, kFollowOrbitPitchMax);
	Vec3 behind = Forward(orbitPitch, rig.yaw);
	Vec3 rightVector{Sine(PawnDegToRad(rig.yaw)), -Cosine(PawnDegToRad(rig.yaw)), 0.0f};

	Vec3 desired;
	for (int axis = 0; axis < 3; axis++) {
		desired[axis] = rig.anchor[axis] - behind[axis] * back + rightVector[axis] * right;
	}
	desired.z += up;
	return desired;
}

}  // namespace

void RigPrograms::StepFollow(RigState &rig, const RigSubject &subject, float dt, const World &world) {
	bool respawned = rig.running && subject.alive && rig.deadSeconds > 0.0f;
	bool doneWithDeath = !subject.alive && rig.deadSeconds > kFollowUsableAfterDeathSeconds;
	if (!subject.present || respawned || doneWithDeath || (!subject.alive && !rig.running)) {
		rig.running = false;
	}
	if (!subject.present || (!subject.alive && !rig.running)) {
		return;
	}

	if (!rig.running) {
		StartFollowRig(rig, subject);
	}

	float back = subject.onGround || !subject.alive ? kFollowBack : kFollowAirBack;
	RigSpring(rig.distance, rig.distanceRate, back, kFollowAirOmega, dt);

	if (subject.alive) {
		rig.anchor = subject.eye;
		RigSpringAngle(rig.yaw, rig.yawRate, subject.angles[1], kFollowAngleOmega, dt);
		RigSpringAngle(rig.pitch, rig.pitchRate, subject.angles[0] * kFollowPitchShare, kFollowAngleOmega, dt);
	} else {
		rig.deadSeconds += dt;
		RigSpringAngle(rig.pitch, rig.pitchRate, kFollowDeathPitch, kFollowAngleOmega * 0.5f, dt);
	}

	// The camera keeps its place relative to the subject rigidly, so it never
	// trails behind a jump; walls pull it in at once and let it out slowly.
	Vec3 desired = FollowDesiredOrigin(rig);
	Vec3 clear;
	RigClearPath(world, rig.anchor, desired, clear);
	float reach = RigShareOfPath(rig.anchor, desired, clear);
	if (reach < rig.reach) {
		rig.reach = reach;
		rig.reachRate = 0.0f;
	} else {
		RigSpring(rig.reach, rig.reachRate, reach, kFollowReachOmega, dt);
	}
	rig.origin = RigLerp(rig.anchor, desired, rig.reach);

	Vec3 viewDirection = Forward(rig.pitch, rig.yaw);
	for (int axis = 0; axis < 3; axis++) {
		rig.look[axis] = rig.anchor[axis] + viewDirection[axis] * kFollowLookAhead;
	}
	if (!subject.alive) {
		rig.look = rig.anchor;
	}

	rig.usable = Distance(rig.origin, rig.anchor) >= kFollowMinClearance;
}

}  // namespace director
