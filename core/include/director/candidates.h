// Copyright 2026 ETF2L Contributors, Dave
//
// What the cut policy decides between (candidates.inc): candidates for the
// next shot, the policy's view of the shot on air, their priorities and
// timing, and the sample lookups every rule shares. The plugin's
// GetTickInterval() is the tickInterval parameter here, the director's
// (Director::TickInterval()).
#pragma once

#include <string>

#include "director/cameras.h"
#include "director/math.h"
#include "director/objective.h"
#include "director/planned_scene.h"
#include "director/rigs.h"
#include "director/shots.h"
#include "director/snapshots.h"
#include "director/world.h"

namespace director {

// Forced candidate scores, highest wins when several are due.
constexpr float kPriorityUber = 150.0f;
constexpr float kPriorityMedicDeath = 120.0f;
constexpr float kPriorityKill = 100.0f;
constexpr float kPriorityRoundStart = 90.0f;
constexpr float kPriorityPush = 110.0f;  // planned rigs: a team's push (FindPush), above kills and captures
constexpr float kPriorityCapture = 80.0f;
constexpr float kPriorityFightOverview = 70.0f;
constexpr float kPriorityEstablishing = 60.0f;

// How long a forced shot stays on after its event.
constexpr float kKillTailSeconds = 2.5f;
constexpr float kUberSeconds = 8.0f;
// A push (planned rigs) may still be cut to this long after its start.
constexpr float kPushLateSeconds = 3.0f;
constexpr float kMedicDeathTailSeconds = 2.0f;
constexpr float kCaptureShotSeconds = 6.0f;
// A capture is checked for defenders and the attackers' push at this step,
// the snapshot interval, from its event to kCaptureShotSeconds after it.
constexpr float kCaptureCheckStepSeconds = 0.5f;
// The point rig frames a capture only when it stays steady this long past it.
constexpr float kPointRigTailSeconds = 2.0f;
// The round start shot lasts until this long after the round went live, which
// is looked up to this far ahead and taken as kRoundWaitSeconds otherwise.
constexpr float kRoundLiveTailSeconds = 2.0f;
constexpr float kRoundWaitLimitSeconds = 15.0f;
constexpr float kRoundWaitSeconds = 5.0f;

// A shot on a player who dies stays on this long after the death, so viewers
// see it, and is then over.
constexpr float kDeathGraceSeconds = 1.0f;
// A follow rig keeps looking at the body this long; it pulls back meanwhile.
constexpr float kRigDeathGraceSeconds = 1.5f;
// Kills and medic deaths are cut this share of the lead time ahead, varied
// per event between the two.
constexpr float kLeadFactorMin = 0.7f;
constexpr float kLeadFactorMax = 1.5f;
// A fixed camera is not held or extended past this long on air.
constexpr float kStaticShotLimitSeconds = 8.0f;
// A rig shot is left this long before its rig jumps or loses its view.
constexpr float kRigLeaveAheadSeconds = 0.75f;
// A shot whose subject is gone is still held when a forced cut comes this soon.
constexpr float kGoneHoldSeconds = 1.0f;

// A cut that would land this close to the event or after it shows nothing,
// so the event is dropped instead of cut late.
constexpr float kKillLatestLeadSeconds = 0.5f;
constexpr float kMedicDeathLatestLeadSeconds = 0.3f;

// A forced shot cannot be interrupted by an equal or lower priority until
// this long after its event and this long after its cut.
constexpr float kPostEventProtectSeconds = 1.0f;
constexpr float kPostCutProtectSeconds = 2.5f;

// A kill by someone else waits when the player on air frags again this soon after it.
constexpr float kStreakSeconds = 3.0f;

// A current filler target keeps the camera unless a rival scores this much more.
constexpr float kFillerStickiness = 1.3f;
// A player shown in one of the last shots, not the current one, scores less,
// so the camera does not hop back and forth between the same players.
constexpr float kRecentTargetPenalty = 0.7f;
constexpr float kRecentTargetSeconds = 12.0f;

// Filler scores are capped here so they compare with forced priorities, and
// a player below the action threshold is held for the long shot length.
constexpr float kFillerScoreCap = 100.0f;
constexpr float kFillerActionThreshold = 20.0f;

// After this many first person shots in a row the next filler player shot is
// a third person rig shot, if a rig can take it.
constexpr int kFirstPersonStreakLimit = 4;
// When nothing happens, a wide shot of the contested point at least this often.
constexpr float kEstablishingIntervalSeconds = 45.0f;
constexpr float kEstablishingSeconds = 6.0f;
// A jump this soon makes a player's filler shot a third person rig shot.
constexpr float kJumpLookaheadSeconds = 2.5f;

// The wide rig on air already shows an event when both players are within
// this angle of its view and this distance of it.
constexpr float kWideCoverAngle = 35.0f;
constexpr float kWideCoverDistance = 2200.0f;

// A wide shot of a fight needs this many players engaged, each with an enemy
// this close; its score grows by this much per engaged player over the base.
constexpr int kOverviewMinEngaged = 6;
constexpr int kOverviewEngagedBase = 4;
constexpr float kOverviewScorePerPlayer = 6.0f;
constexpr float kOverviewExtraSeconds = 2.0f;
constexpr float kEngagedRadius = 1000.0f;
// No two wide shots closer together than this.
constexpr float kWideRepeatSeconds = 10.0f;

// Both teams need this many players this close to the contested point for an
// overview from a map camera.
constexpr int kFightPlayersPerTeam = 2;
constexpr float kFightRadius = 1200.0f;

constexpr int kNoCamera = -1;  // NO_CAMERA
// computed.inc: the camera index of a computed camera, and its field of view.
constexpr int kComputedCamera = -2;   // COMPUTED_CAMERA
constexpr float kComputedFov = 90.0f; // COMPUTED_FOV

// Control point positions are on the floor; cameras look at the players
// standing on them, this far up.
constexpr float kPointLookHeight = 64.0f;

// Two computed cameras this close together count as the same view.
constexpr float kSameComputedCameraDistance = 64.0f;

constexpr int kShotHistoryLength = 6;  // SHOT_HISTORY_LENGTH

enum class Decision {
	Keep,    // leave the current shot alone
	Extend,  // same view, new duration and bookkeeping
	Cut,     // switch to the candidate
};

struct Candidate {
	ShotKind kind = ShotKind::FirstPerson;
	int target = 0;
	int target2 = 0;
	int camera = 0;  // map camera index, kComputedCamera, or kNoCamera for player and rig shots
	int rig = 0;     // rig index for rig shots, kNoRig otherwise
	Vec3 position;   // computed cameras only
	Vec3 angles;     // computed cameras only
	float duration = 0.0f;
	float score = 0.0f;
	int eventTick = 0;  // the fact this frames, 0 for fillers
	std::string reason;
	PlannedScene scene;  // a planned rig's scene (rig a planned rig index)

	void SetPlayer(ShotKind kind, int target, int target2, float duration, float score, int eventTick,
	               const std::string &reason);
	void SetRig(int rig, int target, float duration, float score, int eventTick, const std::string &reason);
	void SetCamera(int camera, int target, float duration, float score, int eventTick, const std::string &reason);
	void SetComputedCamera(Vec3 position, Vec3 angles, int target, float duration, float score, int eventTick,
	                       const std::string &reason);
	bool SameView(ShotKind kind, int target, int camera, int rig, Vec3 position) const;
};

struct PolicyInput {
	int broadcastTick = 0;
	int leadTicks = 0;
	int minShotTicks = 0;
	int maxShotTicks = 0;
	int windowTicks = 0;
	bool useMapCameras = false;   // false makes every fixed shot a computed camera
	float captureRadius = 0.0f;   // distance from the point at which players count for a capture
	int capturePushPlayers = 0;   // attackers that make an uncontested capture a forced shot, 0 forces every capture
	bool hasCurrent = false;
	ShotKind currentKind = ShotKind::FirstPerson;
	int currentTarget = 0;
	int currentCamera = 0;
	int currentRig = 0;
	Vec3 currentPosition;  // fixed shots only
	Vec3 currentAngles;    // fixed shots only
	float currentScore = 0.0f;
	int currentStartTick = 0;
	int currentEndTick = 0;
	int currentEventTick = 0;  // 0 while a filler is on air
	int64_t currentSceneKey = 0;   // the planned scene's key while one is on air
	// With planned rigs the round start shot (the rollout) cuts this long
	// after the round start instead of the lead before it: the players stand
	// in their spawn then. 0 without planned rigs.
	int roundStartDelayTicks = 0;
};

// What the policy remembers of the shots it cut to.
struct ShotMemory {
	int tick = 0;
	ShotKind kind = ShotKind::FirstPerson;
	int target = 0;
	int rig = 0;
};

// The map camera that sees the players on a control point, kNoCamera if none.
int FindCameraForPoint(const Cameras &cameras, const World &world, const ControlPointState &point);

// The policy judges players by their snapshots, never by live client state,
// so the same decisions come out of a replayed timeline.
bool IsKnownAt(const Snapshots &snapshots, int client, int tick);
bool IsAliveAt(const Snapshots &snapshots, int client, int tick);
bool IsMedicAt(const Snapshots &snapshots, int client, int tick);

// Ticks of at least seconds (SecondsToTicks).
int SecondsToTicks(float seconds, float tickInterval);
// True once the event plus its tail lie behind the broadcast tick.
bool IsStale(int eventTick, int broadcastTick, float tailSeconds, float tickInterval);
// True once a cut could no longer lead the event by latestLeadSeconds.
bool IsTooLate(int eventTick, int broadcastTick, float latestLeadSeconds, float tickInterval);
// Seconds from the broadcast tick until tick, never negative.
float TicksToSecondsAhead(int tick, int broadcastTick, float tickInterval);

inline float MinFloat(float a, float b) { return a < b ? a : b; }

}  // namespace director
