// Copyright 2026 ETF2L Contributors, Dave
#include "director/policy_context.h"

namespace director {

bool PolicyContext::SceneOfRig(int rig, int fromTick, PlannedScene &scene) const {
	if (IsPlannedRig(rig)) {
		scene = director.Current().scene;
		return true;
	}
	Candidate candidate;
	candidate.SetRig(rig, 0, 0.0f, 0.0f, 0, "");
	return director.PlannedRigOf(candidate, fromTick, scene) != kNoRig;
}

int PolicyContext::RigSteadyUntil(int rig, int fromTick, int toTick) const {
	PlannedScene scene;
	if (!Planned() || !SceneOfRig(rig, fromTick, scene)) {
		return GetRigs().SteadyUntil(rig, fromTick, toTick);
	}
	PlannedRigs &planned = director.GetPlannedRigs();
	PlanInputs inputs = Plan();
	int until = planned.SteadyUntil(inputs, scene, fromTick, toTick);
	// A new world shot needs a spot that sees its players; the one on air
	// keeps its own.
	bool isWorld = scene.type == PlannedRigType::Wide || scene.type == PlannedRigType::Point;
	bool isOnAir = planned.IsOnAir() && planned.Scene().SameAs(scene);
	if (until == 0 || !isWorld || isOnAir || fromTick != broadcastTick) {
		return until;
	}
	return planned.WorldSpotQualityOf(inputs, scene) >= Tuning().minimumQuality ? until : 0;
}

bool PolicyContext::RigSteadyBetween(int rig, int fromTick, int toTick) const {
	PlannedScene scene;
	if (!Planned() || !SceneOfRig(rig, fromTick, scene)) {
		return GetRigs().IsSteadyBetween(rig, fromTick, toTick);
	}
	return director.GetPlannedRigs().SteadyUntil(Plan(), scene, fromTick, toTick) >= toTick;
}

}  // namespace director
