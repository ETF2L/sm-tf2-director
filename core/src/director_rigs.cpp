// Copyright 2026 ETF2L Contributors, Dave
//
// The stepping part of rigs.inc in replay and live mode, and what the policy asks of
// the rig programs (RigWide_BestSpot, ComputedCamera_Find).
#include "director/director.h"
#include "director/rig_programs.h"

namespace director {

bool RigPrograms::Step(Rigs &rigs, const RigInputs &inputs, int tick, float dt, float tickInterval) {
	RigSubjects subjects;
	for (int client = 1; client <= kMaxPlayers; client++) {
		subjects[static_cast<size_t>(client)] = ReadRecordedSubject(inputs.snapshots, client, tick);
	}

	StepPrograms(rigs, inputs, subjects, tick, dt);
	return rigs.SampleIfDue(tick, tickInterval);
}

void RigPrograms::StepPrograms(Rigs &rigs, const RigInputs &inputs, const RigSubjects &subjects, int tick, float dt) {
	for (int client = 1; client <= kMaxPlayers; client++) {
		StepFollow(rigs.State(client), subjects[static_cast<size_t>(client)], dt, inputs.world);
	}

	StepWide(rigs.State(kRigWide), inputs, tick, dt);
	StepPoint(rigs.State(kRigPoint), inputs, tick, dt);
}

bool Director::StepRigs(int tick, float dt, const World &world) {
	RigInputs inputs{snapshots_, objective_, world};
	return rigPrograms_.Step(rigs_, inputs, tick, dt, tickInterval_);
}

void Director::StepRigsLive(int tick, float dt, const RigSubjects &subjects, const World &world) {
	RigInputs inputs{snapshots_, objective_, world};
	rigPrograms_.StepPrograms(rigs_, inputs, subjects, tick, dt);
}

bool Director::SampleRigs(int tick) {
	return rigs_.SampleIfDue(tick, tickInterval_);
}

bool RigWideBestSpot(Director &director, int tick, Vec3 look, float sideYaw, const World &world, Vec3 &origin) {
	RigInputs inputs{director.GetSnapshots(), director.GetObjective(), world};
	return director.GetRigPrograms().WideBestSpot(inputs, tick, look, sideYaw, origin);
}

int RigsDebugClearChoices(const Director &director, Vec3 look, float distance, const World &world, int &firstClear) {
	return director.GetRigPrograms().DebugClearChoices(look, distance, world, firstClear);
}

bool ComputedCameraFind(Director &director, int tick, Vec3 lookAt, Vec3 towardSide, const World &world, Vec3 &origin,
                        Vec3 &angles) {
	float sideYaw = ArcTangent2(towardSide.y, towardSide.x) * 180.0f / kFloatPi;
	if (!RigWideBestSpot(director, tick, lookAt, sideYaw, world, origin)) {
		return false;
	}

	Vec3 direction = lookAt - origin;
	AnglesOf(direction, angles.x, angles.y);
	angles.z = 0.0f;
	return true;
}

}  // namespace director
