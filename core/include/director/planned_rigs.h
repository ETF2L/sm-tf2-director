// Copyright 2026 ETF2L Contributors, Dave
//
// The planned rigs: the shot on air, when it is a planned rig shot, gets its
// camera path planned at the broadcast tick from what the stores know up to
// the live tick, at most PlanTuning::horizonSeconds ahead. Every director
// step the poses before the broadcast tick are sent (they are what
// spectators see) and the rest of the shot is planned anew from the last
// sent pose, so what was seen stays continuous.
//
// Each rig type turns its scene into target poses (where the camera should
// be and what it looks at, per pose tick); the planner core (rig_planner.h)
// makes a flyable path of them through the free space (free_space.h).
//
// The wide and point rigs keep the causal rigs' looks: their look points are
// the causal wide and point rig's samples, their camera spots are chosen for
// the known future.
//
// A sent pose's usable has the causal rigs' meaning (IsPlannedPoseUsable),
// so the timeline log's rig lines read the same for both kinds of rig.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

#include "director/free_space.h"
#include "director/objective.h"
#include "director/plan_tuning.h"
#include "director/planned_scene.h"
#include "director/rig_planner.h"
#include "director/rigs.h"
#include "director/snapshots.h"
#include "director/timeline.h"
#include "director/trace_memo.h"

namespace director {

class World;

// A choke of the map: a narrowing of the passage on a route between control
// points (its middle, the route's direction through it and its width), or a
// control point's area (its position and radius: entering it is going
// through).
struct Choke {
	Vec3 center;
	Vec3 along;
	float width = 0.0f;
	float radius = 0.0f;  // above 0: a point's area
};
// One piece of the work of finding the chokes: a control point's area (at
// from, the capture radius around it) or the narrowings along the route
// from from to to.
struct ChokeTask {
	bool isArea = false;
	Vec3 from;
	Vec3 to;
	float radius = 0.0f;
};

// A sample of a choke route: where, its direction there and the passage's
// width.
struct ChokeSample {
	Vec3 point;
	Vec3 along;
	float width = 0.0f;
};

// The chokes still to find, in the order they are added, and how far the
// first route has come: its search done (routed: its samples known, empty
// without a route) and the width measured at its first measured samples.
// searchTraces counts the traces its cut short searches have sent so far.
struct ChokeWork {
	std::vector<ChokeTask> tasks;  // empty: none queued
	size_t next = 0;
	bool routed = false;
	std::vector<ChokeSample> samples;
	size_t measured = 0;
	long searchTraces = 0;
};

// The map's chokes (FindPush): those of the control points once, and those
// from the teams' sides of a single point once a round start tells where
// they are. Their work goes on over as many director steps as the step's
// trace budget needs (ChokeWork); chokes holds those found so far, computed
// and sidesComputed tell that a part is complete. Their routes run through a
// free space of their own that knows the world alone, never the players, so
// the chokes are the same live, in a replay and offline.
struct ChokeMemo {
	bool computed = false;
	bool sidesComputed = false;
	std::vector<Choke> chokes;
	std::unique_ptr<FreeSpace> space;  // made at the first FindPush
	ChokeWork work;
};

// What the planned rigs read at one director step.
struct PlanInputs {
	const Snapshots &snapshots;
	const Timeline &timeline;
	const Objective &objective;
	const Rigs &rigs;  // the causal rigs' samples
	const World &world;
	float tickInterval = 0.015f;
	int broadcastTick = 0;
	// The newest tick the planner may read: the live tick, at most the
	// planning horizon ahead.
	int lookaheadTick = 0;
	// sm_etf2l_director_capture_radius: a team reached a point this close.
	float captureRadius = 700.0f;
	// The director step's trace meter (PlannedRigs::Traces, which world then
	// is too); without one (a test's inputs) the budget never runs out.
	const TraceMemo *traces = nullptr;
	// The planned rigs' free space, for the routes a rig's targets follow
	// (the point rig's way ahead, a push's choke), and the chokes found so
	// far (Director::PlanInputsAt gives the planned rigs' own). Without the
	// space those take the straight line and no push is found.
	FreeSpace *space = nullptr;
	ChokeMemo *chokes = nullptr;

	int Ticks(float seconds) const;
	// True once this director step's traces reached its budget
	// (PlanTuning::stepTraceBudget).
	bool IsBudgetSpent() const { return traces != nullptr && traces->IsSpent(); }
};

// The jump rig's camera spot for a scene, judged on the arc from just
// before the takeoff to the scene's end: seenShare of it in sight.
struct JumpCamera {
	bool hasArc = false;
	Vec3 spot;
	Vec3 center;    // the arc's middle
	Vec3 firstEye;  // the jumper's eyes at the arc's start
	float seenShare = 0.0f;
};

// What a scene's planning keeps from one director step to the next.
struct SceneMemory {
	bool hasSpot = false;
	int spotTick = 0;
	Vec3 spot;            // a spot in the world (jump, push); point: where it looks towards
	Vec3 spotCenter;      // push: the fight's middle the spot was chosen around
	int team = 0;         // point: the capturing team, whose group the camera stands behind
	// point: the way from the point towards where it looks, every
	// kRouteSampleUnits, around walls where the free space has a route.
	std::vector<Vec3> route;
	float yaw = 0.0f;     // an orbit around the look point (wide)
	float pitch = 0.0f;
	float distance = 0.0f;
	// The camera's last sent place, when the shot is on air already: a new
	// spot near it is a short flight.
	bool hasCamera = false;
	Vec3 camera;
	// The tick the scene's shot was first planned at.
	int shotStartTick = 0;
	// A jump scene's camera for this plan, when PlannedRigs has it already
	// (it keeps one per jump, PlannedRigs::JumpCameraOf): JumpTargets takes
	// it instead of choosing it again.
	bool hasJumpCamera = false;
	JumpCamera jumpCamera;
};

// The targets of a scene at the pose ticks fromTick, fromTick + poseTicks,
// ... up to toTick; reads nothing after inputs.lookaheadTick. Chooses the
// scene's spot into memory when it needs one. Throws std::logic_error when a
// rig type's target function gives other than one target per pose tick.
std::vector<PlanTarget> SceneTargets(const PlanInputs &inputs, const PlannedScene &scene, SceneMemory &memory,
                                     int fromTick, int toTick, const PlanTuning &tuning);

// The follow rig's targets: over the right shoulder of the scene's subject,
// turned after their aim of the coming moments, pulled in before walls come.
std::vector<PlanTarget> FollowTargets(const PlanInputs &inputs, const PlannedScene &scene, int fromTick, int toTick,
                                      const PlanTuning &tuning);
// The wide rig's: the causal wide rig's look, from an orbit spot chosen for
// the players it frames over the coming seconds.
std::vector<PlanTarget> WideTargets(const PlanInputs &inputs, SceneMemory &memory, int fromTick, int toTick,
                                    const PlanTuning &tuning);
// The point rig's: low behind the group of the team capturing the point,
// looking ahead towards the next point in the team's direction, or where the
// enemies come from on a single or a last point.
std::vector<PlanTarget> PointTargets(const PlanInputs &inputs, const PlannedScene &scene, SceneMemory &memory,
                                     int fromTick, int toTick, const PlanTuning &tuning);

// A round's rollout (the rollout rig): both teams' way from their
// spawn to the contested point, the attackers first (on a neutral point the
// team farther from it at the start, which arrives later). Both halves have
// fixed lengths: the first, from the round start shot's cut through the
// players frozen in their spawn, ends rolloutFirstAfterLiveSeconds after the
// round goes live, the second lasts rolloutSecondSeconds.
struct RolloutPlan {
	int liveTick = 0;
	int point = kNoPoint;
	Vec3 place;               // the point's position
	int teams[2] = {0, 0};    // shown first, second
	int medics[2] = {0, 0};   // their medics at the round going live, 0: the team's group
	int cutTick = 0;          // the second half's start

	// The scene of one half (0 or 1): the first ends at the cut, the second
	// rolloutSecondSeconds after it.
	PlannedScene Half(int half, const PlanInputs &inputs, const PlanTuning &tuning) const;
};

// The rollout of the round that went live at liveTick, from what the stores
// know up to inputs.lookaheadTick. Returns false without a contested point,
// or when a team has no players.
bool FindRollout(const PlanInputs &inputs, int liveTick, const PlanTuning &tuning, RolloutPlan &plan);
// Where a rollout's subject is at tick: its medic's eyes, or the centroid of
// its team's biggest group at eye height. Returns false without one.
bool RolloutSubjectAt(const PlanInputs &inputs, const PlannedScene &scene, int tick, const PlanTuning &tuning,
                      Vec3 &eye);
// The rollout rig's targets: flying backwards along the subject's way to the
// point, rolloutAhead units ahead of it and rolloutUp above its eyes,
// looking back at it.
std::vector<PlanTarget> RolloutTargets(const PlanInputs &inputs, const PlannedScene &scene, int fromTick, int toTick,
                                       const PlanTuning &tuning);

// A blast jump worth a jump shot (the jump rig): a soldier's or
// demoman's rocket or sticky jump with damage or a kill to another player
// within jumpHitSeconds of the takeoff. The shot runs from jumpBeforeSeconds
// before the takeoff to jumpAfterSeconds after the hit (the first player
// damaged), or after the landing without a hit.
struct JumpPlan {
	int jumper = 0;
	int takeoffTick = 0;
	int hitTick = 0;      // 0 without a hit
	int target = 0;       // the first player hit, 0 for none
	int landingTick = 0;  // the jumper on the ground again, or the longest flight
	Vec3 landing;

	PlannedScene Scene(const PlanInputs &inputs, const PlanTuning &tuning) const;
};

// The first blast jump of client taking off from fromTick up to toTick that
// is worth a jump shot, from what the stores know up to the lookahead.
bool FindBlastJump(const PlanInputs &inputs, int client, int fromTick, int toTick, const PlanTuning &tuning,
                   JumpPlan &plan);
// The jump rig's camera for a scene (JumpCamera). Reads the jumper from just
// before the takeoff to the scene's end, nothing after inputs.lookaheadTick:
// with the lookahead at or past the scene's end it depends on the scene
// alone (IsJumpArcKnown).
JumpCamera ChooseJumpCamera(const PlanInputs &inputs, const PlannedScene &scene, const PlanTuning &tuning);
// True if the lookahead reaches every tick ChooseJumpCamera reads of the
// scene, so its answer stays the same as the lookahead moves on.
bool IsJumpArcKnown(const PlanInputs &inputs, const PlannedScene &scene);
// The jump rig's targets (memory.jumpCamera when it has one, else
// ChooseJumpCamera): a side view of the arc from the side that sees all
// of it and the target, far enough to fit the flight, drifting a little with
// the jumper it looks at.
std::vector<PlanTarget> JumpTargets(const PlanInputs &inputs, const PlannedScene &scene, SceneMemory &memory,
                                    int fromTick, int toTick, const PlanTuning &tuning);

// A team's push (the push rig): its medic going through a choke of
// the map (a narrowing under pushChokeMaxWidth on the routes between the
// control points, on a single point from each team's side to it, or into a
// control point's area within the capture radius) towards the enemies, an enemy within pushEnemyNear of him then, with
// pushTeammatesThrough teammates going through it within pushTeammateSeconds
// of him, all of them going on at the enemies, and a fight between the
// teams following within pushFightSeconds. It ends on a capture of the team, a wipe (either team down to pushWipePlayers),
// the team turning back, or after pushMaxSeconds (a push by an uber: after
// the uber's own shot of kUberSeconds and pushMaxSeconds more, as its push
// shot follows that one).
enum class PushEnd { Capture, Wipe, TurnedBack, Longest };

struct PushPlan {
	int team = 0;
	int medic = 0;
	int point = kNoPoint;
	Vec3 place;
	int startTick = 0;
	int endTick = 0;
	PushEnd end = PushEnd::Longest;
	bool byUber = false;

	PlannedScene Scene() const;
};

// The first push of team whose medic goes through a choke from fromTick up
// to toTick (its start pushBeforeSeconds before that, its place the choke),
// from what the stores know up to the lookahead. The chokes are those found
// so far (ChokeMemo): finding them goes on in each call, within the step's
// trace budget.
bool FindPush(const PlanInputs &inputs, int team, int fromTick, int toTick, const PlanTuning &tuning,
              PushPlan &plan);
// The push of the medic's team through the choke that the ubering medic
// leads during his uber (from uberTick for kUberSeconds), as a push by an
// uber (PushPlan::byUber): its shot follows the uber's own.
bool FindPushOfUber(const PlanInputs &inputs, int team, int medic, int uberTick, const PlanTuning &tuning,
                    PushPlan &plan);
// The push rig's targets: low behind the medic along his movement (pushBack
// back, pushUp above his eyes) looking ahead of him, moving forward through
// the pushing players at that height and turning towards the middle of both
// teams for pushFlyoverSeconds, then at the spot that sees the most players
// of both teams over the rest of the push (at most pushOverviewPitch up and
// pushOverviewDistance away), drifting there and looking at that middle.
std::vector<PlanTarget> PushTargets(const PlanInputs &inputs, const PlannedScene &scene, SceneMemory &memory,
                                    int fromTick, int toTick, const PlanTuning &tuning);

// The quality of a wide or point scene's spot chosen at the broadcast tick,
// 0 to 1, 0 when fewer than worldMinSightShare of its poses over the coming
// seconds see their look point (WorldSightShare). Wide: the share of the
// players around its look point it sees (its view of the look point without
// players around); point: that sight share.
float WorldSpotQuality(const PlanInputs &inputs, const PlannedScene &scene, const PlanTuning &tuning);

// The share of the scene's targets from fromTick to toTick, every
// spotJudgeStepSeconds, whose pose would be usable (IsPlannedPoseUsable);
// 0 without a target.
float WorldSightShare(const PlanInputs &inputs, const PlannedScene &scene, SceneMemory &memory, int fromTick,
                      int toTick, const PlanTuning &tuning);

// RigSample::usable of a planned pose of a rig of type, in the causal rigs'
// meaning (it sees its subject and is not inside geometry), each rig type by
// the causal rule nearest it: the follow rig as the causal follow rig (its
// camera at least kFollowMinClearance from the subject's eyes, the target's
// anchor), every other planned rig as the causal wide rig's sight (a
// kRigHullKeep box flies clear from the target's look point to the camera,
// which also fails for a camera inside geometry). A pose without a target
// (its subject unknown there) is not usable. One hull trace at most, done
// only for the poses that go on air.
bool IsPlannedPoseUsable(const PlanPose &pose, PlannedRigType type, const World &world);

// The causal rig's look point at tick, between its samples unless it jumped
// in between. Returns false without a sample at or before tick.
bool CausalLookAt(const Rigs &rigs, int rig, int tick, Vec3 &look);

// 0 to 1: how much of a small box of space around position is free.
float RoomAroundCamera(Vec3 position, const World &world, float distance);
// 0 to 1: how much of a camera's view from camera towards look a wall, beam
// or prop nearer than distance covers: the share of rays across the view
// (90 degrees wide, 16:9) that hit one. Floors do not count.
float ViewCoverage(Vec3 camera, Vec3 look, const World &world, float distance);
// A world rig's view from camera of look: the camera's box fits and its path
// from the look point to the camera runs clear. A look point too near the
// world for the box (KeepTargetsClear learns nothing from it either) needs a
// clear line of sight and the box to fly from the camera at least
// worldMinReach of the way towards it.
bool HasWorldView(const World &world, Vec3 camera, Vec3 look, const PlanTuning &tuning);
// 0 to 1: how closed a spot's view of look is (PlanTuning::spotMaxCovered).
float SpotViewCoverage(Vec3 camera, Vec3 look, const World &world, const PlanTuning &tuning);
// True if the mean SpotViewCoverage of the camera's views of looks (summed
// in their order) is at most spotMaxCovered: the same answer as computing
// them all, with the rays cast one by one only until the rest cannot change
// it. Throws std::invalid_argument without a look.
bool IsViewOpen(Vec3 camera, const std::vector<Vec3> &looks, const World &world, const PlanTuning &tuning);

// The best scored of the spots offered, preferring those with an open view
// (SpotViewCoverage at most spotMaxCovered) to any other.
template <typename Spot>
class SpotChoice {
public:
	void Offer(const Spot &spot, float score, bool isOpen) {
		bool isBetter = !found_ || (isOpen && !bestIsOpen_) || (isOpen == bestIsOpen_ && score > bestScore_);
		if (!isBetter) {
			return;
		}
		best_ = spot;
		bestScore_ = score;
		bestIsOpen_ = isOpen;
		found_ = true;
	}
	// False if no spot of this score can be better than the best, open or
	// not (an open best is beaten only by an open spot that scores more):
	// its openness need not be judged then.
	bool CanTake(float score) const { return !found_ || !bestIsOpen_ || score > bestScore_; }
	bool Found() const { return found_; }
	const Spot &Best() const { return best_; }

private:
	Spot best_{};
	float bestScore_ = 0.0f;
	bool bestIsOpen_ = false;
	bool found_ = false;
};

// What the trace budget of the director steps (PlanTuning::stepTraceBudget)
// cost the planned rigs: the work it left out. All stay 0 while no step
// reaches the budget.
struct PlanBudgetStats {
	long keptPlans = 0;          // replans left out, the previous plan kept
	long shortenedPlans = 0;     // replans that stopped at the near horizon
	long deferredJudgments = 0;  // jump and world spot judgments left to a later step
};

class PlannedRigs {
public:
	// Throws std::invalid_argument for a tuning whose step trace budget,
	// step route cells or trace memo capacity is not positive.
	explicit PlannedRigs(const PlanTuning &tuning = {});

	const PlanTuning &Tuning() const { return tuning_; }
	// Settings::rigMaxFlight: the longest flight within a shot from now on.
	// Throws std::invalid_argument for one that is not a positive, finite
	// number of seconds.
	void SetMaxFlight(float seconds);
	FreeSpace &Space() { return space_; }
	const FreeSpace &Space() const { return space_; }
	// The free space and the chokes for PlanInputs: what they keep are
	// answers about the map, which planning from a const director adds to.
	FreeSpace *PlanningSpace() const { return &space_; }
	ChokeMemo *PlanningChokes() const { return &chokes_; }

	// A new replay or map: nothing on air, the free space and the kept
	// traces forgotten.
	void Reset();
	// The map's control points changed: its chokes are found anew, through
	// the free space the old ones were (it knows the world alone).
	void ForgetChokes();

	// A director step of broadcastTick begins (the same tick again
	// continues it): the planned rigs trace world through Traces() from now
	// on, within the step's budget.
	void BeginStep(const World &world, int broadcastTick);
	// The world the planned rigs trace while directing on world: the trace
	// memo once a step began on world, else world itself.
	const World &PlanWorld(const World &world) const;
	// The trace memo and meter of the steps, nullptr before a step began on
	// world.
	const TraceMemo *Traces(const World &world) const;
	const TraceMemo &Traces() const { return traces_; }
	const PlanBudgetStats &BudgetStats() const { return budgetStats_; }

	// The shot on air from broadcastTick is a planned shot of scene: a cut
	// to it, or the same scene continued (Extend) when it is on air already.
	void Begin(const PlannedScene &scene, int broadcastTick);
	// The shot on air is no planned shot any more.
	void Stop();
	bool IsOnAir() const { return onAir_; }
	const PlannedScene &Scene() const { return scene_; }

	// The planned poses before broadcastTick, which have gone on air since
	// the last call, appended to sent in tick order, each with its usable
	// (IsPlannedPoseUsable).
	void TakeSentPoses(int broadcastTick, const World &world, std::vector<PlanPose> &sent);
	// Plans the rest of the shot on air anew from the last sent pose, up to
	// shotEndTick plus the tail, at most the horizon ahead; before any pose
	// was sent, from the shot's first pose tick not broadcast yet, starting
	// at its first valid target (PlanPath). With the step's trace budget
	// spent, the poses past the near horizon (PlanTuning::budgetNearSeconds)
	// are not planned anew: the previous plan is kept when it reaches the
	// near horizon, else the new one ends there.
	void Replan(const PlanInputs &inputs, int shotEndTick);
	// The planned pose at or before tick, false without one.
	bool PoseAt(int tick, PlanPose &pose) const;
	// Where the planned rig's camera and look point are at any tick of the
	// shot on air, as a frame shows them: between two poses on the line
	// from one to the next, unless the later one jumped (the earlier is held
	// until it); before the first pose the first, after the last the last.
	// From the last sent pose on, while the shot is on air. Returns false
	// without a pose, or for a tick before the last sent pose.
	bool FramePoseAt(int tick, Vec3 &origin, Vec3 &look) const;

	// The last tick from fromTick up to toTick at which the scene's rig can
	// still show it (its subject there, its look continuous, the scene not
	// over), 0 when it cannot at fromTick.
	int SteadyUntil(const PlanInputs &inputs, const PlannedScene &scene, int fromTick, int toTick) const;
	// How much of a jump scene's arc its camera sees, 0 to 1; kept per jump.
	// With the step's trace budget spent, a jump not judged yet is 0 for
	// this step and judged by a later one.
	float JumpSeenShare(const PlanInputs &inputs, const PlannedScene &scene);
	// WorldSpotQuality, kept for the director step (the policy asks it for
	// the same scene several times at one broadcast tick). With the step's
	// trace budget spent, a scene not judged yet in this step is 0.
	float WorldSpotQualityOf(const PlanInputs &inputs, const PlannedScene &scene);

private:
	// What a jump's camera depends on: the scene's jumper, ticks, target and
	// landing, and the tick interval.
	using JumpKey = std::tuple<int, int, int, int, int, uint32_t, uint32_t, uint32_t, uint32_t>;
	static JumpKey JumpKeyOf(const PlanInputs &inputs, const PlannedScene &scene);
	// ChooseJumpCamera, kept per jump once its arc is known (IsJumpArcKnown).
	JumpCamera JumpCameraOf(const PlanInputs &inputs, const PlannedScene &scene);
	// True if the plan has a pose at or after tick.
	bool PlanReaches(int tick) const;
	// False when scene is on air and none of its planned poses from fromTick
	// over the next worldBlindSeconds (up to toTick) sees what it looks at:
	// the shot has gone blind and it ends.
	bool IsPlanSeeing(const PlanInputs &inputs, const PlannedScene &scene, int fromTick, int toTick) const;

	PlanTuning tuning_;
	mutable FreeSpace space_;
	mutable ChokeMemo chokes_;
	TraceMemo traces_;
	PlanBudgetStats budgetStats_;
	bool onAir_ = false;
	PlannedScene scene_;
	SceneMemory memory_;
	int startTick_ = 0;
	// The plan: poses already sent are gone, the rest comes.
	std::vector<PlanPose> plan_;
	bool hasSent_ = false;
	PlanPose lastSent_;
	// JumpSeenShare's answers by jumper and takeoff.
	std::map<std::pair<int, int>, float> jumpSeenShares_;
	// The cameras of jumps whose arcs are known.
	std::map<JumpKey, JumpCamera> jumpCameras_;
	// WorldSpotQualityOf's answers of the step at qualityTick_, by the
	// scene's rig type, point and lookahead.
	int qualityTick_ = 0;
	std::map<std::tuple<int, int, int>, float> qualities_;
};

}  // namespace director
