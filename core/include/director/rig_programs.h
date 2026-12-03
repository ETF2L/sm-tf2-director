// Copyright 2026 ETF2L Contributors, Dave
//
// The rig programs (rig_math, rig_follow, rig_wide, rig_point, computed.inc
// and the stepping part of rigs.inc): what moves the camera rigs. Their
// static state of the plugin lives in this class.
//
// Rigs_Step in replay mode is Director::StepRigs (director_rigs.cpp), in live
// mode Director::StepRigsLive with Director::SampleRigs. The plugin read the
// control points from the live server even in a replay; here they come from
// the recorded objective samples at the rig step's tick (see objective.h),
// also live.
#pragma once

#include <array>

#include "director/math.h"
#include "director/objective.h"
#include "director/rigs.h"
#include "director/snapshots.h"

namespace director {

class Director;
class World;

// The stores a rig program reads.
struct RigInputs {
	const Snapshots &snapshots;
	const Objective &objective;
	const World &world;
};

constexpr int kPointSpotCount = 162;  // POINT_SPOT_COUNT

// One subject per client, 1 to kMaxPlayers; index 0 is unused.
using RigSubjects = std::array<RigSubject, kMaxPlayers + 1>;

class RigPrograms {
public:
	// Orders the point rig's spots, which the plugin does at its first scene.
	RigPrograms();

	// Rigs_Step with live false: every follow rig from the recorded player
	// samples, then the wide and the point rig, then the sample if one is due.
	// Returns true when the rigs took a sample.
	bool Step(Rigs &rigs, const RigInputs &inputs, int tick, float dt, float tickInterval);
	// The programs of Rigs_Step without its sample: every follow rig from its
	// subject, then the wide and the point rig. Live, the subjects are the
	// plugin's ReadLiveSubject and the rig entities move from the states
	// before the sample (Rigs::SampleIfDue) clears their jumps.
	void StepPrograms(Rigs &rigs, const RigInputs &inputs, const RigSubjects &subjects, int tick, float dt);

	// RigFollow_Step, RigWide_Step and RigPoint_Step: one program step of rig.
	static void StepFollow(RigState &rig, const RigSubject &subject, float dt, const World &world);
	void StepWide(RigState &rig, const RigInputs &inputs, int tick, float dt);
	void StepPoint(RigState &rig, const RigInputs &inputs, int tick, float dt);

	// RigWide_BestSpot: the best spot for a fixed camera on look from the side
	// sideYaw points to, scored like the wide rig's spots for the players near
	// look at tick. Returns false when no spot sees look. Replaces the wide
	// rig's subjects, as in the plugin.
	bool WideBestSpot(const RigInputs &inputs, int tick, Vec3 look, float sideYaw, Vec3 &origin);
	// Rigs_DebugClearChoices: how many wide spots around look are clear at
	// distance, scored with the wide subjects the last step or search left;
	// firstClear receives the first, -1 for none.
	int DebugClearChoices(Vec3 look, float distance, const World &world, int &firstClear) const;

private:
	// The spots of the point rig in order of preference (OrderSpots).
	struct PointSpot {
		float yaw = 0.0f;
		float distance = 0.0f;
		float height = 0.0f;
		float swing = 0.0f;
	};

	// The alive players of one tick (CollectAlivePlayers, ReadStepPlayers).
	struct AlivePlayers {
		std::array<Vec3, kMaxPlayers + 1> positions{};
		std::array<int, kMaxPlayers + 1> teams{};
		int count = 0;
	};

	static AlivePlayers CollectAlivePlayers(const Snapshots &snapshots, int tick);

	// The wide program (rig_wide.inc).
	bool FindWideFocus(const RigState &rig, const RigInputs &inputs, int tick, Vec3 &focus, Vec3 &side,
	                   float &spread);
	bool FocusOnContestedPoint(const RigInputs &inputs, int tick, const AlivePlayers &players, Vec3 &focus,
	                           Vec3 &side, float &spread);
	void AddWideSubject(Vec3 position);
	bool ChooseWideOrbit(RigState &rig, float distance, float dt, const World &world, float &yaw, float &pitch,
	                     float &orbitDistance) const;
	int BestWideChoice(Vec3 look, float sideYaw, float distance, const World &world) const;
	float ScoreWideChoice(int choice, Vec3 look, float sideYaw, float distance, const World &world) const;

	// The point program (rig_point.inc).
	bool FindPointSubject(RigState &rig, const RigInputs &inputs, int tick, float dt, int &point, int &team) const;
	int ThreatenedPoint(const RigInputs &inputs, int tick, const ObjectiveSample &objective, const RigState &rig,
	                    int &team) const;
	int PushingTeam(const RigInputs &inputs, int tick, int point, const ObjectiveSample &objective) const;
	float PushYaw(const RigInputs &inputs, int tick, int point, int team, Vec3 position) const;
	void PointLook(int tick, Vec3 position, float pushYaw, Vec3 eye, const World &world, Vec3 &look) const;
	void StartPointScene(RigState &rig, int tick, int point, int team, Vec3 position, Vec3 eye, float pushYaw,
	                     RigJump cause, const World &world) const;
	void ChoosePathSpot(RigState &rig, Vec3 eye, const World &world) const;
	void SetPathSpot(RigState &rig, int spot) const;
	void ReadStepPlayers(const Snapshots &snapshots, int tick);
	int PlayersCentroidNear(int tick, Vec3 position, int team, Vec3 &centroid) const;
	int PlayersCentroidWithin(int tick, Vec3 position, int team, float radius, Vec3 &centroid) const;

	// s_WideSubjects and s_WideSubjectCount: the chests of the players the
	// wide rig frames, set by FindWideFocus and WideBestSpot.
	std::array<Vec3, kMaxPlayers + 1> wideSubjects_{};
	int wideSubjectCount_ = 0;

	// s_SpotYaws and its companions.
	std::array<PointSpot, kPointSpotCount> spots_{};

	// s_StepPlayerOrigins and its companions: the alive players of the tick
	// the point rig steps, read once per step.
	AlivePlayers stepPlayers_;
	int stepPlayersTick_ = -1;
};

// ComputedCamera_Find: a camera looking at lookAt from the side towardSide
// points to (a horizontal direction from the subject), at the spot
// RigWide_BestSpot finds for the players there at tick. Returns false if no
// spot sees lookAt; origin and angles receive the camera.
bool ComputedCameraFind(Director &director, int tick, Vec3 lookAt, Vec3 towardSide, const World &world, Vec3 &origin,
                        Vec3 &angles);
// RigWide_BestSpot on the director's stores and rig programs.
bool RigWideBestSpot(Director &director, int tick, Vec3 look, float sideYaw, const World &world, Vec3 &origin);
// Rigs_DebugClearChoices on the director's rig programs.
int RigsDebugClearChoices(const Director &director, Vec3 look, float distance, const World &world, int &firstClear);

}  // namespace director
