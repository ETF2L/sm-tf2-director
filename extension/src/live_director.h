// Copyright 2026 ETF2L Contributors, Dave
//
// The one director of the game server, which the natives drive: the
// library's Director for the current map, the decision waiting for its
// broadcast, the live subjects of the next rig step and the rig poses of the
// last one. Everything here runs on the game thread.
#ifndef TF2DIRECTOR_LIVE_DIRECTOR_H
#define TF2DIRECTOR_LIVE_DIRECTOR_H

#include <array>
#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "director/director.h"
#include "director/rig_programs.h"
#include "director/world.h"
#include "usage_error.h"

namespace tf2director {

// A rig's pose after the programs' step, before its sample clears the jump:
// what the plugin moves the rig's entities to.
struct RigPose {
	bool running = false;
	director::Vec3 origin;
	director::Vec3 look;
	bool jumped = false;
};

// The planned shot on air: its planned rig, which of the rig's two entity
// pairs shows it (a new scene of a rig type takes the pair the last one did
// not, so a cut never moves a pair that is on air) and the broadcast tick its
// scene went on air at.
struct PlannedShot {
	int rig = director::kNoRig;
	int pair = 0;
	int sceneStartTick = 0;
};

// What the director steps of the map cost on the game thread: Decide,
// StartShot and FinishStep of each step together, in milliseconds.
struct StepTimes {
	int steps = 0;
	float median = 0.0f;
	float p99 = 0.0f;
	float max = 0.0f;
};

class LiveDirector {
public:
	// A new director for the map: no cameras or control points, the default
	// settings, no broadcast delay, its stores empty, nothing on air and its
	// log closed. The tick interval is parsed already (parse::TickInterval).
	void Reset(const std::string &mapName, float tickInterval);
	// The director; UsageError before the first Reset and after the
	// driving plugin unloaded. Every method below but Reset needs it.
	director::Director &Get();
	const director::Director &Get() const;

	void AddCamera(const director::MapCamera &camera);
	void ClearControlPoints();
	// Returns the new point's index.
	int AddControlPoint(director::Vec3 position);

	// Decides for the broadcast tick; a decision other than Keep waits for
	// StartShot or ForgetCurrentShot.
	director::ShotDecision Decide(int broadcastTick, const director::World &world);
	// Puts the waiting decision on air; UsageError without one.
	void StartShot(int serverTick);
	// Forgets the shot on air and the waiting decision.
	void ForgetCurrentShot();
	// Ends the director step of the broadcast tick (Director::FinishStep)
	// and keeps its cost.
	void FinishStep(int broadcastTick, const director::World &world);
	// The planned shot on air; false without one.
	bool GetPlannedShot(PlannedShot &shot) const;
	// The planned rig's camera and look at tick (PlannedRigs::FramePoseAt).
	bool PlannedPoseAt(int tick, director::Vec3 &origin, director::Vec3 &look) const;
	StepTimes GetStepTimes() const;

	// Closes the timeline log; returns whether the log opened last was
	// written whole, every line and its close (true when none was opened
	// since Reset). A log closed another way (by opening the next one, by
	// Reset or with the driving plugin) is not reported.
	bool CloseLog();

	// The follow rig subject of client for the next StepRigs.
	void SetRigSubject(int client, const director::RigSubject &subject);
	// Steps the rigs live with the subjects set since the last step, keeps
	// their poses and samples them when due, the rig lines into the log.
	// Returns whether they sampled.
	bool StepRigs(int tick, float dt, const director::World &world);
	// The pose of rig after the last StepRigs; UsageError for a rig out of
	// range.
	const RigPose &PoseOf(int rig) const;

private:
	struct WaitingShot {
		bool waiting = false;
		director::ShotDecision decided;
		int broadcastTick = 0;
	};

	void ApplyMap();
	// Adds the time since start to the step being directed.
	void CountStepTime(std::chrono::steady_clock::time_point start);

	director::MapInfo map_;
	std::unique_ptr<director::Director> director_;
	WaitingShot waiting_;
	director::RigSubjects subjects_{};
	std::array<RigPose, director::kRigCount> poses_{};

	PlannedShot planned_;
	// The pair the last scene of each planned rig type took.
	std::array<int, director::kPlannedRigTypes> lastPair_{};
	double stepMilliseconds_ = 0.0;
	std::vector<float> stepTimes_;
};

} // namespace tf2director

#endif // TF2DIRECTOR_LIVE_DIRECTOR_H
