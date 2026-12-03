// Copyright 2026 ETF2L Contributors, Dave
//
// What the cut policy's rules read: the director's stores and the world, with
// the plugin's tick helpers at the director's tick interval
// (GetTickInterval() is Director::TickInterval()).
//
// The director is not const: a computed camera (ComputedCameraFind) replaces
// the wide rig's subjects, as RigWide_BestSpot does in the plugin.
#pragma once

#include "director/director.h"
#include "director/world.h"

namespace director {

struct PolicyContext {
	Director &director;
	const World &world;
	// The broadcast tick being directed (input.broadcastTick). Rules frame
	// candidates from other ticks too, but the live server stays at this one.
	int broadcastTick;

	PolicyContext(Director &director, const World &world, int broadcastTick)
	    : director(director), world(world), broadcastTick(broadcastTick) {}

	const Timeline &GetTimeline() const { return director.GetTimeline(); }
	const Snapshots &GetSnapshots() const { return director.GetSnapshots(); }
	const Objective &GetObjective() const { return director.GetObjective(); }
	const Cameras &GetCameras() const { return director.GetCameras(); }
	const Rigs &GetRigs() const { return director.GetRigs(); }
	float TickInterval() const { return director.TickInterval(); }

	// SecondsToTicks, TicksToSecondsAhead, IsStale and IsTooLate of candidates.inc.
	int Ticks(float seconds) const { return SecondsToTicks(seconds, TickInterval()); }
	float SecondsAhead(int tick, int broadcastTick) const {
		return TicksToSecondsAhead(tick, broadcastTick, TickInterval());
	}
	bool Stale(int eventTick, int broadcastTick, float tailSeconds) const {
		return IsStale(eventTick, broadcastTick, tailSeconds, TickInterval());
	}
	bool TooLate(int eventTick, int broadcastTick, float latestLeadSeconds) const {
		return IsTooLate(eventTick, broadcastTick, latestLeadSeconds, TickInterval());
	}
	bool KnownAt(int client, int tick) const { return IsKnownAt(GetSnapshots(), client, tick); }
	bool AliveAt(int client, int tick) const { return IsAliveAt(GetSnapshots(), client, tick); }
	bool MedicAt(int client, int tick) const { return IsMedicAt(GetSnapshots(), client, tick); }

	// The plugin's Objective_GetPoint reads the live server, whose present
	// is the broadcast delay ahead of the broadcast tick being directed: the
	// point's state at Director::LiveTickAt(broadcastTick).
	bool LivePoint(int index, ControlPointState &point) const {
		return GetObjective().PointAt(index, director.LiveTickAt(broadcastTick), point);
	}

	// ---------------------------------------------------- planned rigs
	// Whether rig shots go on air on planned rigs (Settings::plannedRigs).
	bool Planned() const { return director.GetSettings().plannedRigs; }
	PlanInputs Plan() const { return director.PlanInputsAt(broadcastTick, world); }
	const PlanTuning &Tuning() const { return director.GetPlannedRigs().Tuning(); }
	// The scene the planned rig of rig (a causal or a planned rig index)
	// shows from fromTick: a causal rig's planned equivalent, or the scene
	// on air for a planned rig. Returns false for a causal rig without one.
	bool SceneOfRig(int rig, int fromTick, PlannedScene &scene) const;
	// Rigs::SteadyUntil, or with planned rigs how long the rig's planned
	// equivalent can show its scene.
	int RigSteadyUntil(int rig, int fromTick, int toTick) const;
	// Rigs::IsSteadyBetween, or with planned rigs whether the planned
	// equivalent shows its scene until toTick.
	bool RigSteadyBetween(int rig, int fromTick, int toTick) const;
};

}  // namespace director
