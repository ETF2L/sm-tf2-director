// Copyright 2026 ETF2L Contributors, Dave
//
// The camera rigs' data (rig_types.inc) and their sample store (rigs.inc):
// rig 0 is the wide rig, rig N for a client N follows that player, and the
// point rig comes after the clients' rigs. Every RIG_SAMPLE_SECONDS each
// running rig's pose is sampled into the store with whether it is usable and
// whether it jumped, which the director reads at the broadcast tick.
//
// The rig programs (RigFollow_Step, RigWide_Step, RigPoint_Step) and the
// live rig entities are not here.
#pragma once

#include <array>
#include <vector>

#include "director/math.h"
#include "director/snapshots.h"

namespace director {

constexpr int kRigWide = 0;                   // RIG_WIDE
constexpr int kRigPoint = kMaxPlayers + 1;    // RIG_POINT
constexpr int kRigCount = kMaxPlayers + 2;    // RIG_COUNT
constexpr int kNoRig = -1;                    // NO_RIG

// The HLTV client adds the view height to both chase targets.
constexpr float kRigViewHeight = 72.0f;      // RIG_VIEW_HEIGHT
constexpr float kRigSampleSeconds = 0.5f;    // RIG_SAMPLE_SECONDS
constexpr float kRigHull = 10.0f;            // RIG_HULL
// The wide rig picks spots whose view has this much room around it, and
// gives a spot up when even a thin view is blocked for a moment.
constexpr float kRigHullChoose = 16.0f;      // RIG_HULL_CHOOSE
constexpr float kRigHullKeep = 4.0f;         // RIG_HULL_KEEP
// A follow rig's camera pulled in nearer its subject's eyes than this is
// not usable (the follow rig's FOLLOW_MIN_CLEARANCE).
constexpr float kFollowMinClearance = 36.0f;

// The numbers are the timeline log's "cause".
enum class RigJump {
	None = 0,
	Start = 1,     // the rig started
	NewScene = 2,  // its subject moved too far to follow
	Blocked = 3,   // its view got blocked
};

struct RigSample {
	int tick = 0;
	Vec3 origin;  // camera position
	Vec3 look;    // the point it looks at
	bool usable = false;  // sees its subject and is not inside geometry
	bool jumped = false;  // moved discontinuously since the previous sample
	RigJump jumpCause = RigJump::None;
	int point = 0;  // point rig: the control point it frames
};

// The smoothed state of one rig program.
struct RigState {
	bool running = false;
	Vec3 origin;
	Vec3 velocity;
	Vec3 look;
	Vec3 lookVelocity;
	float yaw = 0.0f;
	float yawRate = 0.0f;
	float pitch = 0.0f;
	float pitchRate = 0.0f;
	float distance = 0.0f;  // wide rig: orbit distance, yaw and pitch its orbit angles; follow rig: how far back
	float distanceRate = 0.0f;
	float sideYaw = 0.0f;
	float sideYawRate = 0.0f;
	float searchSeconds = 0.0f;   // wide rig: time since the last search for a better spot; point rig: since the openness
	float openness = 0.0f;        // point rig: share of its view that is open, see ViewOpenness
	float blockedSeconds = 0.0f;  // wide rig: how long its view has been blocked
	int choice = 0;               // wide rig: the orbit spot it holds, see WideChoiceOrbit
	float betterSeconds = 0.0f;   // wide rig: how long a preferred spot has been clear
	Vec3 anchor;                  // the subject's eyes, frozen where they died; point rig: the point's eye level
	int point = 0;                // point rig: the control point it frames
	int team = 0;                 // point rig: the team whose push it looks along
	float sceneSeconds = 0.0f;    // point rig: time on its path since it chose it
	float holdSeconds = 0.0f;     // point rig: time since nobody captures its point
	float pathYaw = 0.0f;         // point rig: the middle of its arc, a world yaw around the point
	float pathScale = 0.0f;       // point rig: share of its full distance the spot allows
	float pathHeight = 0.0f;      // point rig: share of its full height the spot allows
	float pathSwing = 0.0f;       // point rig: share of its full swing the spot allows
	bool spotIsRoomy = false;     // point rig: its spot kept the camera far enough from the point when chosen
	float arcSign = 0.0f;         // point rig: which way along its arc it moves, 1 or -1
	float reach = 0.0f;           // share of the wanted offset walls allow, smoothed outwards
	float reachRate = 0.0f;
	float deadSeconds = 0.0f;
	bool jumped = false;
	RigJump jumpCause = RigJump::None;
	bool usable = false;
};

// What a rig program needs to know about its subject at one moment.
struct RigSubject {
	bool present = false;
	bool alive = false;
	bool onGround = false;
	Vec3 eye;
	float angles[2] = {0.0f, 0.0f};
};

// Ticks of at least seconds (SecondsToRigTicks).
int SecondsToRigTicks(float seconds, float tickInterval);

// A follow rig's subject from the recorded player samples, interpolated at
// tick (ReadRecordedSubject): present when the client has a sample there and
// is on RED or BLU, with the eyes RIG_VIEW_HEIGHT - 4 above the origin.
RigSubject ReadRecordedSubject(const Snapshots &snapshots, int client, int tick);

// The rigs' states and their sample store.
class Rigs {
public:
	// Rigs_Clear: forgets the samples and stops every rig; the rest of each
	// rig's state stays, as in the plugin.
	void Clear();

	RigState &State(int rig) { return states_[static_cast<size_t>(rig)]; }
	const RigState &State(int rig) const { return states_[static_cast<size_t>(rig)]; }

	// The tail of Rigs_Step: every RIG_SAMPLE_SECONDS (and at the first call)
	// records each running rig's sample at tick and clears its jump. Returns
	// true when it sampled. The plugin took a last sample tick of 0 for
	// "none yet"; here a sample at tick 0 counts like any other.
	bool SampleIfDue(int tick, float tickInterval);
	// RecordRigSample: the running rig's sample at tick, in tick order;
	// clears its jump. Throws std::logic_error for a rig out of range.
	void Record(int rig, int tick);
	bool HasSampled() const { return hasSampled_; }
	// The tick SampleIfDue last sampled at, 0 before it sampled.
	int LastSampleTick() const { return lastSampleTick_; }

	// The newest sample of rig at or before tick. Returns false if there is
	// none or rig is out of range.
	bool GetAt(int rig, int tick, RigSample &sample) const;
	// True if the rig is usable at every sample from fromTick to toTick and
	// does not jump in between, so a shot on it shows a continuous, clear view.
	bool IsSteadyBetween(int rig, int fromTick, int toTick) const;
	// The last tick from fromTick on, up to toTick, at which the rig is still
	// steady, 0 if it is not steady at fromTick.
	int SteadyUntil(int rig, int fromTick, int toTick) const;
	// The oldest sample of rig after tick. Returns false if there is none.
	bool GetAfter(int rig, int tick, RigSample &sample) const;
	// The last tick from fromTick on, up to toTick, at which the rig's look
	// is still continuous: it runs and neither starts anew nor moves to a new
	// scene (a blocked view does not count; usable is not asked), and frames
	// point unless point is kNoPoint. 0 without a sample at fromTick.
	int LookSteadyUntil(int rig, int fromTick, int toTick, int point) const;
	void Prune(int tick);
	int SampleCount(int rig) const;

private:
	using Samples = std::vector<RigSample>;

	std::array<RigState, kRigCount> states_{};
	std::array<Samples, kRigCount> samples_;
	bool hasSampled_ = false;
	int lastSampleTick_ = 0;
};

}  // namespace director
