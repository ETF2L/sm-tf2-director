// Copyright 2026 ETF2L Contributors, Dave
//
// The director (etf2l-director.sp without its engine parts): its settings,
// the map, the stores, the rigs and the shot on air, and the bookkeeping of a
// cut. The policy (policy.h) and the rig programs (rig_programs.h) are
// ported on top of it.
//
// The world is never stored: whatever traces takes it as a parameter.
#pragma once

#include <string>

#include "director/cameras.h"
#include "director/candidates.h"
#include "director/map.h"
#include "director/objective.h"
#include "director/planned_rigs.h"
#include "director/policy.h"
#include "director/rig_programs.h"
#include "director/rigs.h"
#include "director/shots.h"
#include "director/snapshots.h"
#include "director/timeline.h"
#include "director/timeline_log.h"

namespace director {

constexpr float kDefaultTickInterval = 0.015f;
constexpr float kDirectorIntervalSeconds = 0.25f;  // DIRECTOR_INTERVAL_SECONDS
constexpr float kSnapshotIntervalSeconds = 0.5f;   // SNAPSHOT_INTERVAL_SECONDS
// How far behind the broadcast tick facts and samples are kept, so rules can
// still look at what just happened on screen.
constexpr float kHistoryBehindBroadcastSeconds = 10.0f;  // HISTORY_BEHIND_BROADCAST_SECONDS
// The replay steps the rigs this many ticks at a time (REPLAY_RIG_STEP_TICKS).
constexpr int kReplayRigStepTicks = 4;

// The plugin's cvars, at their defaults.
struct Settings {
	float leadTime = 2.0f;        // sm_etf2l_director_lead_time
	float minShot = 4.0f;         // sm_etf2l_director_min_shot
	float maxShot = 10.0f;        // sm_etf2l_director_max_shot
	float holdMargin = 1.0f;      // sm_etf2l_director_hold_margin
	bool mapCameras = true;       // sm_etf2l_director_map_cameras
	float captureRadius = 700.0f; // sm_etf2l_director_capture_radius
	int capturePush = 4;          // sm_etf2l_director_capture_push
	// The shot on air takes a planned rig (planned_rigs.h) instead of a
	// causal one: live it needs stvcameras. Off, the director is the
	// SourcePawn plugin's, whose golden replays it repeats.
	bool plannedRigs = true;    // sm_etf2l_director_planned_rigs
	// A planned camera flies within its shot unless the flight would take
	// longer; then it jumps (PlanTuning::maxFlightSeconds).
	float rigMaxFlight = 4.0f;  // sm_etf2l_director_rig_max_flight
};

// What one director step decided for a broadcast tick (Policy_Decide and
// Policy_CandidateToShot), before the shot goes on air.
struct ShotDecision {
	Decision decision = Decision::Keep;
	Candidate candidate;  // unless Keep
	Shot shot;            // unless Keep: what to broadcast
};

// The shot on air (g_CurrentShot and its companions).
struct CurrentShot {
	Shot shot;
	bool has = false;    // g_HasCurrentShot
	int startTick = 0;   // g_CurrentShotStartTick
	int endTick = 0;     // g_CurrentShotEndTick
	int eventTick = 0;   // g_CurrentShotEventTick
	int camera = kNoCamera;  // g_CurrentShotCamera
	float score = 0.0f;  // g_CurrentShotScore
	// With planned rigs: the planned rig a rig shot is on air on and its
	// scene; kNoRig for a shot on no planned rig.
	int plannedRig = kNoRig;
	PlannedScene scene;
};

class Director {
public:
	// Starts with empty stores and no shot, as after OnMapStart.
	Director(const MapInfo &map, const Settings &settings);

	const MapInfo &Map() const { return map_; }
	// Takes a map's cameras and control points read after the start, as a
	// live server does once its entities are there: the cameras anew, the
	// points with the objective samples kept. Points other than before (in
	// count or a position) have their chokes found anew
	// (PlannedRigs::ForgetChokes).
	void SetMap(const MapInfo &map);
	const Settings &GetSettings() const { return settings_; }
	// The cvars changed: every later decision takes them. Throws
	// std::invalid_argument for a max flight that is not a positive, finite
	// number of seconds.
	void SetSettings(const Settings &settings);
	float TickInterval() const { return tickInterval_; }
	// Throws std::invalid_argument for a tick interval that is not a positive,
	// finite number of seconds.
	void SetTickInterval(float tickInterval);
	// SecondsToTicks at the director's tick interval.
	int SecondsToTicks(float seconds) const { return director::SecondsToTicks(seconds, tickInterval_); }

	Timeline &GetTimeline() { return timeline_; }
	const Timeline &GetTimeline() const { return timeline_; }
	Snapshots &GetSnapshots() { return snapshots_; }
	const Snapshots &GetSnapshots() const { return snapshots_; }
	Objective &GetObjective() { return objective_; }
	const Objective &GetObjective() const { return objective_; }
	const Cameras &GetCameras() const { return cameras_; }
	Rigs &GetRigs() { return rigs_; }
	const Rigs &GetRigs() const { return rigs_; }
	TimelineLogWriter &Log() { return log_; }

	const CurrentShot &Current() const { return current_; }
	// g_LastRigTick: the tick the rigs were last stepped to live, 0 before.
	int LastRigTick() const { return lastRigTick_; }
	void SetLastRigTick(int tick) { lastRigTick_ = tick; }
	// What the plugin's GetGameTickCount() gives the shot lines: the tick of
	// the server writing the log, 0 unless set.
	void SetServerTick(int tick) { serverTick_ = tick; }
	// tv_delay in seconds: how far the live server's present is ahead of the
	// broadcast tick. LoadTimeline takes the recording line's delay.
	float BroadcastDelay() const { return broadcastDelay_; }
	void SetBroadcastDelay(float seconds) { broadcastDelay_ = seconds; }
	// The live server tick at broadcastTick: what the plugin's reads of the
	// live server (Objective_GetPoint) see while directing broadcastTick.
	int LiveTickAt(int broadcastTick) const { return broadcastTick + SecondsToTicks(broadcastDelay_); }

	// ResetStores: empties the timeline, snapshot, objective and rig stores
	// and forgets the shot on air.
	void ResetStores();
	// ForgetCurrentShot.
	void ForgetCurrentShot();
	// Timer_Direct's pruning: drops what lies further behind the broadcast
	// tick than kHistoryBehindBroadcastSeconds.
	void PruneHistory(int broadcastTick);

	// Resets the stores and reads the timeline log at path into them
	// (StartReplay and the loading phase). Takes the log's tick interval when
	// it has one, unless it is the %.6f truncation the plugin writes of the
	// director's own (0.015 is written 0.014999): a log recorded live then
	// replays at the live server's exact tick interval. Returns false if the
	// file cannot be read.
	bool LoadTimeline(const std::string &path, ReplayInfo &info);

	// DescribeCurrentShot: the policy's view of the shot on air at the
	// broadcast tick.
	PolicyInput DescribeCurrentShot(int broadcastTick) const;
	// StartShot once the shot went out (in a replay every shot counts as
	// forced): puts the shot on air, tells the policy and writes its line
	// into the log.
	void StartShot(const Shot &shot, const Candidate &candidate, int broadcastTick, bool extend);

	// The policy's state and decisions (policy.h); DirectAt is defined with
	// them in director_policy.cpp.
	Policy &GetPolicy() { return policy_; }
	const Policy &GetPolicy() const { return policy_; }
	// The decision of a director step for the broadcast tick, nothing on air
	// yet: with planned rigs the poses that went on air before it into the
	// log as rig lines, then DescribeCurrentShot, Policy_Decide (which updates
	// the policy's state) and Policy_CandidateToShot. Live, the caller puts
	// the shot on air with StartShot and broadcasts it, or calls
	// ForgetCurrentShot when it cannot be broadcast, and ends the step with
	// FinishStep.
	ShotDecision Decide(int broadcastTick, const World &world);
	// The end of a director step, after the decision went on air (or was
	// kept): with planned rigs, the rest of the planned shot on air is planned
	// anew (PlannedRigs::Replan).
	void FinishStep(int broadcastTick, const World &world);
	// One director step of a replay: Decide, StartShot and FinishStep for the
	// broadcast tick. Returns its decision.
	Decision DirectAt(int broadcastTick, const World &world);
	// The replay's directing phase (BeginDirecting, StepReplayDirector):
	// DirectAt every DIRECTOR_INTERVAL_SECONDS from firstTick to lastTick.
	// Returns the number of cuts. Throws std::invalid_argument for ticks
	// outside 0 to kMaxLogTick and std::logic_error when the tick interval
	// gives no positive step. With planned rigs, the planned poses go
	// into the log as rig lines as they go on air.
	int DirectReplay(int firstTick, int lastTick, const World &world);

	// The rig programs' state (rig_programs.h); StepRigs is defined with them
	// in director_rigs.cpp.
	RigPrograms &GetRigPrograms() { return rigPrograms_; }
	const RigPrograms &GetRigPrograms() const { return rigPrograms_; }
	// Rigs_Step over the recorded samples (replay mode): every rig program one
	// step of dt seconds at the tick; returns whether the rigs took a sample.
	bool StepRigs(int tick, float dt, const World &world);
	// Rigs_Step in live mode up to the rig entities: every rig program one
	// step of dt seconds at the tick, the follow rigs from the given live
	// subjects. The caller moves the rig entities from the states and then
	// calls SampleRigs.
	void StepRigsLive(int tick, float dt, const RigSubjects &subjects, const World &world);
	// The tail of Rigs_Step: the rigs' samples if one is due at tick, which
	// clears their jumps; returns whether they took one.
	bool SampleRigs(int tick);

	// The planned rigs (planned_rigs.h), used with Settings::plannedRigs.
	PlannedRigs &GetPlannedRigs() { return plannedRigs_; }
	const PlannedRigs &GetPlannedRigs() const { return plannedRigs_; }
	// What the planned rigs read while directing broadcastTick: the stores up
	// to the live tick, which offline without a recorded delay lies the
	// tuning's offline lookahead ahead.
	PlanInputs PlanInputsAt(int broadcastTick, const World &world) const;
	// The planned rig and scene a candidate takes on air: its own planned
	// rig, or the planned rig of the causal rig it names. Returns kNoRig for
	// a candidate that is no rig shot or without planned rigs.
	int PlannedRigOf(const Candidate &candidate, int broadcastTick, PlannedScene &scene) const;

private:
	// The planned poses that went on air before broadcastTick, as rig lines.
	void WriteSentPoses(int broadcastTick, const World &world);

	MapInfo map_;
	Settings settings_;
	float tickInterval_ = kDefaultTickInterval;

	Timeline timeline_;
	Snapshots snapshots_;
	Objective objective_;
	Cameras cameras_;
	Rigs rigs_;
	TimelineLogWriter log_;

	Policy policy_;
	RigPrograms rigPrograms_;
	PlannedRigs plannedRigs_;

	CurrentShot current_;
	int lastRigTick_ = 0;
	int serverTick_ = 0;
	float broadcastDelay_ = 0.0f;
};

}  // namespace director
