// Copyright 2026 ETF2L Contributors, Dave
//
// The planned follow rig: the causal follow rig's look over the right
// shoulder (rig_follow.cpp), with what the planner knows ahead: the view
// turns after the player's aim of the coming moments, the camera falls back
// before a jump instead of after it, and walls coming up pull it in before
// they are there.
#include <algorithm>
#include <cmath>

#include "director/planned_rigs.h"
#include "director/rig_math.h"
#include "director/world.h"

namespace director {

namespace {

// How far back a dead subject's last alive sample is looked for.
constexpr float kDeathSearchSeconds = 6.0f;

struct FollowFrame {
	bool valid = false;
	bool alive = false;
	Vec3 anchor;
	Vec3 desired;
	Vec3 look;
	float reach = 1.0f;
};

// The mean aim from tick over the next leadSeconds, yaw unwrapped around its
// value at tick.
void MeanAim(const PlanInputs &inputs, int client, int tick, const PlanTuning &tuning, float &pitch, float &yaw) {
	PlayerSample first;
	inputs.snapshots.GetInterpolated(client, tick, first);
	float pitchSum = 0.0f, yawSum = 0.0f;
	int count = 0;
	int until = std::min(tick + inputs.Ticks(tuning.followAimLeadSeconds), inputs.lookaheadTick);
	for (int at = tick; at <= until; at += tuning.poseTicks) {
		PlayerSample sample;
		if (!inputs.snapshots.GetInterpolated(client, at, sample) || !sample.alive) {
			break;
		}
		pitchSum += sample.angles[0];
		yawSum += first.angles[1] + RigAngleDifference(sample.angles[1], first.angles[1]);
		count++;
	}
	if (count == 0) {
		pitch = first.angles[0];
		yaw = first.angles[1];
		return;
	}
	pitch = pitchSum / static_cast<float>(count);
	yaw = yawSum / static_cast<float>(count);
}

// The share of the window around tick the subject spends in the air.
float AirShare(const PlanInputs &inputs, int client, int tick, const PlanTuning &tuning) {
	int half = inputs.Ticks(tuning.followBackSmoothSeconds * 0.5f);
	int from = tick - half;
	int until = std::min(tick + half, inputs.lookaheadTick);
	int air = 0, count = 0;
	for (int at = from; at <= until; at += tuning.poseTicks) {
		PlayerSample sample;
		if (!inputs.snapshots.GetInterpolated(client, at, sample) || !sample.alive) {
			continue;
		}
		air += sample.onGround ? 0 : 1;
		count++;
	}
	return count == 0 ? 0.0f : static_cast<float>(air) / static_cast<float>(count);
}

// The last tick before tick at which the client was alive, 0 if none within
// the search; eye and angles receive their state then.
int LastAliveTick(const PlanInputs &inputs, int client, int tick, const PlanTuning &tuning, Vec3 &eye,
                  float (&angles)[2]) {
	int earliest = tick - inputs.Ticks(kDeathSearchSeconds);
	for (int at = tick; at >= earliest; at -= tuning.poseTicks) {
		RigSubject subject = ReadRecordedSubject(inputs.snapshots, client, at);
		if (subject.present && subject.alive) {
			eye = subject.eye;
			angles[0] = subject.angles[0];
			angles[1] = subject.angles[1];
			return at;
		}
	}
	return 0;
}

Vec3 ShoulderOrigin(Vec3 anchor, float pitch, float yaw, float back, float pull, const PlanTuning &tuning) {
	float smooth = pull * pull * (3.0f - 2.0f * pull);
	float distance = back + (tuning.followDeathBack - back) * smooth;
	float right = tuning.followRight * (1.0f - smooth);
	float up = tuning.followUp + tuning.followDeathUp * smooth;
	float orbitPitch = RigClamp(pitch * tuning.followOrbitPitchShare, tuning.followOrbitPitchMin,
	                            tuning.followOrbitPitchMax);
	Vec3 behind = Forward(orbitPitch, yaw);
	Vec3 rightVector{std::sin(DegToRad(yaw)), -std::cos(DegToRad(yaw)), 0.0f};
	Vec3 desired = anchor - behind * distance + rightVector * right;
	desired.z += up;
	return desired;
}

FollowFrame FrameAt(const PlanInputs &inputs, int client, int tick, const PlanTuning &tuning) {
	FollowFrame frame;
	int readTick = std::min(tick, inputs.lookaheadTick);
	RigSubject subject = ReadRecordedSubject(inputs.snapshots, client, readTick);
	if (!subject.present) {
		return frame;
	}

	float pitch = 0.0f, yaw = 0.0f, pull = 0.0f;
	float back = tuning.followBack;
	if (subject.alive) {
		frame.anchor = subject.eye;
		MeanAim(inputs, client, readTick, tuning, pitch, yaw);
		pitch *= tuning.followPitchShare;
		back += (tuning.followAirBack - tuning.followBack) * AirShare(inputs, client, readTick, tuning);
	} else {
		float angles[2] = {0.0f, 0.0f};
		int deathTick = LastAliveTick(inputs, client, readTick, tuning, frame.anchor, angles);
		if (deathTick == 0) {
			return frame;
		}
		pull = std::min(1.0f, static_cast<float>(tick - deathTick) * inputs.tickInterval /
		                          tuning.followDeathPullSeconds);
		yaw = angles[1];
		pitch = angles[0] * tuning.followPitchShare;
		pitch += (tuning.followDeathPitch - pitch) * pull;
	}

	frame.valid = true;
	frame.alive = subject.alive;
	frame.desired = ShoulderOrigin(frame.anchor, pitch, yaw, back, pull, tuning);
	Vec3 clear;
	RigClearPathWithHull(inputs.world, frame.anchor, frame.desired, tuning.HullOf(tuning.followLimits), clear);
	frame.reach = RigShareOfPath(frame.anchor, frame.desired, clear);
	frame.look = subject.alive ? frame.anchor + Forward(pitch, yaw) * tuning.followLookAhead : frame.anchor;
	return frame;
}

}  // namespace

std::vector<PlanTarget> FollowTargets(const PlanInputs &inputs, const PlannedScene &scene, int fromTick, int toTick,
                                      const PlanTuning &tuning) {
	int count = (toTick - fromTick) / tuning.poseTicks + 1;
	std::vector<FollowFrame> frames(static_cast<size_t>(count));
	for (int index = 0; index < count; index++) {
		frames[static_cast<size_t>(index)] = FrameAt(inputs, scene.subject, fromTick + index * tuning.poseTicks, tuning);
	}

	// A wall coming up pulls the camera in before it comes: each pose takes
	// the shortest reach of the poses ahead within the lead.
	int lead = std::max(1, inputs.Ticks(tuning.followWallLeadSeconds) / tuning.poseTicks);
	std::vector<PlanTarget> targets(static_cast<size_t>(count));
	for (int index = 0; index < count; index++) {
		const FollowFrame &frame = frames[static_cast<size_t>(index)];
		if (!frame.valid) {
			continue;
		}
		float reach = frame.reach;
		for (int ahead = index + 1; ahead < count && ahead <= index + lead; ahead++) {
			if (frames[static_cast<size_t>(ahead)].valid) {
				reach = std::min(reach, frames[static_cast<size_t>(ahead)].reach);
			}
		}
		PlanTarget &target = targets[static_cast<size_t>(index)];
		target.valid = true;
		target.origin = RigLerp(frame.anchor, frame.desired, reach);
		target.look = frame.look;
		target.anchor = frame.anchor;
	}
	return targets;
}

}  // namespace director
