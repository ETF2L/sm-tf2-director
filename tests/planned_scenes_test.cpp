// Copyright 2026 ETF2L Contributors, Dave
//
// The planned rig scenes' start and end conditions on constructed matches:
// a round's rollout, a blast jump and a push.
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "counting_world.h"
#include "director/planned_rigs.h"
#include "director/timeline_log.h"
#include "box_world.h"
#include "scene_fixture.h"
#include "test.h"

using namespace director;

namespace {

constexpr int kRoundStart = 1000;
constexpr int kLive = 1333;
constexpr int kEnd = 3000;
constexpr int kRedMedic = 1, kBlueMedic = 2, kRedScout = 3, kBlueScout = 4;

int Ticks(float seconds) {
	return test::SceneFixture::Ticks(seconds);
}

// RED's medic walks 2300 units to the point's radius at 300 u/s from the
// round going live (7.7 s), BLU's 1300 (4.3 s); a scout of each team walks
// beside its medic.
void AddRollout(test::SceneFixture &match, int owner) {
	match.AddFact(kRoundStart, FactKind::RoundStart);
	match.AddFact(kLive, FactKind::RoundActive);
	match.AddObjective(900, owner);
	match.AddWalker(kRedMedic, kTeamRed, kClassMedic, {-3000.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 300.0f, kLive,
	                kRoundStart, kEnd);
	match.AddWalker(kBlueMedic, kTeamBlue, kClassMedic, {2000.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, 300.0f, kLive,
	                kRoundStart, kEnd);
	match.AddWalker(kRedScout, kTeamRed, kClassScout, {-3000.0f, 100.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 300.0f, kLive,
	                kRoundStart, kEnd);
	match.AddWalker(kBlueScout, kTeamBlue, kClassScout, {2000.0f, 100.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, 300.0f, kLive,
	                kRoundStart, kEnd);
}

}  // namespace

TEST(RolloutOnANeutralPointShowsTheLaterTeamFirst) {
	test::SceneFixture match;
	AddRollout(match, 0);
	PlanTuning tuning;
	PlanInputs inputs = match.Inputs(kRoundStart, kEnd);
	RolloutPlan plan;
	REQUIRE(FindRollout(inputs, kLive, tuning, plan));
	CHECK(plan.point == 0);
	CHECK(plan.teams[0] == kTeamRed);  // farther from the point at the start
	CHECK(plan.teams[1] == kTeamBlue);
	CHECK(plan.medics[0] == kRedMedic);
	CHECK(plan.medics[1] == kBlueMedic);

	// Fixed lengths: the first half ends a set time after the round goes
	// live, the second lasts a set time, however long the teams' ways are.
	PlannedScene first = plan.Half(0, inputs, tuning);
	PlannedScene second = plan.Half(1, inputs, tuning);
	CHECK(plan.cutTick == kLive + inputs.Ticks(tuning.rolloutFirstAfterLiveSeconds));
	CHECK(first.type == PlannedRigType::Rollout);
	CHECK(first.team == kTeamRed);
	CHECK(first.endTick == plan.cutTick);
	CHECK(second.team == kTeamBlue);
	CHECK(second.startTick == plan.cutTick);
	CHECK(second.endTick == plan.cutTick + inputs.Ticks(tuning.rolloutSecondSeconds));
	CHECK(second.subject == kBlueMedic);
	CHECK(!first.SameAs(second));
}

TEST(SceneKeysHoldEveryTickALogMayHold) {
	// A push from tick 2^29 on and a rollout going live at kMaxLogTick: their
	// keys pass the int range.
	PushPlan push;
	push.team = kTeamBlue;
	push.startTick = 600000000;
	CHECK(push.Scene().key == int64_t{600000000} * 4 + kTeamBlue);

	test::SceneFixture match;
	RolloutPlan rollout;
	rollout.liveTick = kMaxLogTick;
	rollout.cutTick = kMaxLogTick;
	PlanInputs inputs = match.Inputs(kRoundStart, kEnd);
	PlannedScene first = rollout.Half(0, inputs, PlanTuning{});
	PlannedScene second = rollout.Half(1, inputs, PlanTuning{});
	CHECK(first.key == int64_t{kMaxLogTick} * 2);
	// The policy tells the second half by its odd key and takes its round
	// from half the key.
	CHECK(second.key > 0);
	CHECK(second.key % 2 == 1);
	CHECK(second.key / 2 == kMaxLogTick);
}

TEST(RolloutOnAHeldPointShowsTheAttackersFirst) {
	test::SceneFixture match;
	AddRollout(match, kTeamRed);
	RolloutPlan plan;
	REQUIRE(FindRollout(match.Inputs(kRoundStart, kEnd), kLive, PlanTuning{}, plan));
	CHECK(plan.teams[0] == kTeamBlue);
	CHECK(plan.teams[1] == kTeamRed);
}

TEST(RolloutLengthsComeFromTheTuning) {
	test::SceneFixture match;
	AddRollout(match, 0);
	PlanTuning tuning;
	tuning.rolloutFirstAfterLiveSeconds = 3.0f;
	tuning.rolloutSecondSeconds = 4.0f;
	// Two seconds after the round went live neither team is near the point:
	// the halves do not wait for it.
	PlanInputs inputs = match.Inputs(kRoundStart, kLive + Ticks(2.0f));
	RolloutPlan plan;
	REQUIRE(FindRollout(inputs, kLive, tuning, plan));
	PlannedScene first = plan.Half(0, inputs, tuning);
	PlannedScene second = plan.Half(1, inputs, tuning);
	CHECK(first.endTick == kLive + inputs.Ticks(3.0f));
	CHECK(second.startTick == first.endTick);
	CHECK(second.endTick == first.endTick + inputs.Ticks(4.0f));
}

TEST(RolloutCameraFliesAheadOfTheMedicLookingBack) {
	test::SceneFixture match;
	AddRollout(match, 0);
	PlanTuning tuning;
	PlanInputs inputs = match.Inputs(kRoundStart, kEnd);
	RolloutPlan plan;
	REQUIRE(FindRollout(inputs, kLive, tuning, plan));
	PlannedScene scene = plan.Half(0, inputs, tuning);
	scene.eventTick = kRoundStart;

	int at = kLive + Ticks(2.0f);
	std::vector<PlanTarget> targets = RolloutTargets(inputs, scene, at, at, tuning);
	REQUIRE(targets.size() == 1);
	REQUIRE(targets[0].valid);
	Vec3 eye{-3000.0f + 300.0f * 2.0f, 0.0f, kRigViewHeight - 4.0f};
	CHECK(Distance(targets[0].look, eye) < 6.0f);
	CHECK(std::abs(targets[0].origin.x - (eye.x + tuning.rolloutAhead)) < 6.0f);
	CHECK(std::abs(targets[0].origin.z - (eye.z + tuning.rolloutUp)) < 0.5f);

	// Before the round goes live the medic stands in the spawn: the camera
	// waits on the way ahead, already looking back.
	targets = RolloutTargets(inputs, scene, kRoundStart - 100, kRoundStart - 100, tuning);
	REQUIRE(targets[0].valid);
	CHECK(std::abs(targets[0].look.x - (-3000.0f)) < 1.0f);
	CHECK(std::abs(targets[0].origin.x - (-3000.0f + tuning.rolloutAhead)) < 6.0f);
}

TEST(RolloutWithoutAMedicFollowsTheBiggestGroup) {
	test::SceneFixture match;
	match.AddFact(kRoundStart, FactKind::RoundStart);
	match.AddFact(kLive, FactKind::RoundActive);
	match.AddObjective(900, 0);
	// RED: two soldiers together and a scout off alone.
	match.AddWalker(1, kTeamRed, kClassSoldier, {-3000.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 240.0f, kLive,
	                kRoundStart, kEnd);
	match.AddWalker(2, kTeamRed, kClassSoldier, {-3000.0f, 200.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 240.0f, kLive,
	                kRoundStart, kEnd);
	match.AddWalker(3, kTeamRed, kClassScout, {-3000.0f, -3000.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 400.0f, kLive,
	                kRoundStart, kEnd);
	match.AddWalker(4, kTeamBlue, kClassMedic, {2000.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, 300.0f, kLive, kRoundStart,
	                kEnd);
	PlanTuning tuning;
	PlanInputs inputs = match.Inputs(kRoundStart, kEnd);
	RolloutPlan plan;
	REQUIRE(FindRollout(inputs, kLive, tuning, plan));
	CHECK(plan.teams[0] == kTeamRed);
	CHECK(plan.medics[0] == 0);
	Vec3 eye;
	REQUIRE(RolloutSubjectAt(inputs, plan.Half(0, inputs, tuning), kLive, tuning, eye));
	CHECK(std::abs(eye.y - 100.0f) < 1.0f);  // between the soldiers, not with the scout
}

namespace {

constexpr int kTakeoff = 2000;
constexpr int kSoldier = 5, kVictim = 6;

// A soldier on the ground until the takeoff, then flying along +x at 1000
// u/s and up, landing 1.2 s later; a victim standing ahead.
void AddBlastJump(test::SceneFixture &match, int playerClass, int damagedPlayer) {
	for (int tick = 1500; tick <= 3000; tick += test::SceneFixture::kSampleTicks) {
		float seconds = tick > kTakeoff ? static_cast<float>(tick - kTakeoff) * test::SceneFixture::kInterval : 0.0f;
		bool airborne = seconds > 0.0f && seconds < 1.2f;
		PlayerSample sample;
		sample.tick = tick;
		sample.origin = {std::min(seconds, 1.2f) * 1000.0f, 0.0f,
		                 airborne ? 600.0f * seconds - 500.0f * seconds * seconds : 0.0f};
		sample.team = kTeamRed;
		sample.playerClass = playerClass;
		sample.alive = true;
		sample.onGround = !airborne;
		match.AddSample(kSoldier, sample);
	}
	match.AddWalker(kVictim, kTeamBlue, kClassScout, {1500.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 0.0f, 0, 1500, 3000);
	match.AddFact(kTakeoff, FactKind::Jump, kSoldier);
	match.AddFact(kTakeoff + 2, FactKind::Damage, kSoldier, kSoldier, 40);  // the jump's own blast
	match.AddFact(kTakeoff + 60, FactKind::Damage, kSoldier, damagedPlayer, 90);
}

}  // namespace

TEST(BlastJumpWithAHitMakesAJumpShot) {
	test::SceneFixture match;
	AddBlastJump(match, kClassSoldier, kVictim);
	PlanTuning tuning;
	PlanInputs inputs = match.Inputs(1800, 3000);
	JumpPlan plan;
	REQUIRE(FindBlastJump(inputs, kSoldier, 1900, 2100, tuning, plan));
	CHECK(plan.takeoffTick == kTakeoff);
	CHECK(plan.hitTick == kTakeoff + 60);
	CHECK(plan.target == kVictim);
	CHECK(std::abs(plan.landingTick - (kTakeoff + Ticks(1.2f))) <= 4);

	PlannedScene scene = plan.Scene(inputs, tuning);
	CHECK(scene.type == PlannedRigType::Jump);
	CHECK(scene.eventTick == plan.hitTick);
	CHECK(scene.endTick == plan.hitTick + inputs.Ticks(tuning.jumpAfterSeconds));

	// The rig shows it from just before the takeoff (a filler that sees the
	// jump coming may start earlier) until the scene ends.
	PlannedRigs rigs(tuning);
	CHECK(rigs.SteadyUntil(inputs, scene, kTakeoff - inputs.Ticks(1.0f), 4000) == scene.endTick);
	CHECK(rigs.SteadyUntil(inputs, scene, kTakeoff - inputs.Ticks(3.0f), 4000) == 0);
	CHECK(rigs.SteadyUntil(inputs, scene, scene.endTick, 4000) == 0);
}

TEST(BlastJumpWithoutAHitOrByAnotherClassMakesNone) {
	test::SceneFixture alone;
	AddBlastJump(alone, kClassSoldier, kSoldier);  // only its own blast
	JumpPlan plan;
	CHECK(!FindBlastJump(alone.Inputs(1800, 3000), kSoldier, 1900, 2100, PlanTuning{}, plan));

	test::SceneFixture scout;
	AddBlastJump(scout, kClassScout, kVictim);
	CHECK(!FindBlastJump(scout.Inputs(1800, 3000), kSoldier, 1900, 2100, PlanTuning{}, plan));

	// The hit later than jumpHitSeconds after the takeoff does not count.
	test::SceneFixture late;
	AddBlastJump(late, kClassSoldier, kSoldier);
	late.AddFact(kTakeoff + Ticks(3.5f), FactKind::Kill, kSoldier, kVictim);
	CHECK(!FindBlastJump(late.Inputs(1800, 3000), kSoldier, 1900, 2100, PlanTuning{}, plan));
}

TEST(JumpCameraSeesTheArcFromTheSide) {
	test::SceneFixture match;
	AddBlastJump(match, kClassSoldier, kVictim);
	PlanTuning tuning;
	PlanInputs inputs = match.Inputs(1950, 3000);
	JumpPlan plan;
	REQUIRE(FindBlastJump(inputs, kSoldier, 1900, 2100, tuning, plan));
	PlannedScene scene = plan.Scene(inputs, tuning);
	JumpCamera camera = ChooseJumpCamera(inputs, scene, tuning);
	REQUIRE(camera.hasArc);
	CHECK(camera.seenShare == 1.0f);
	// Beside the flight along x: off to y, far enough to fit it.
	Vec3 offset = camera.spot - camera.center;
	CHECK(std::abs(offset.y) > std::abs(offset.x));
	CHECK(std::abs(offset.y) >= tuning.jumpMinDistance * 0.99f);

	SceneMemory memory;
	std::vector<PlanTarget> targets = JumpTargets(inputs, scene, memory, kTakeoff, kTakeoff, tuning);
	REQUIRE(targets.size() == 1);
	REQUIRE(targets[0].valid);
	CHECK(std::abs(targets[0].look.z - (kRigViewHeight - 4.0f)) < 1.0f);
	CHECK(memory.hasSpot);
}

TEST(AJumpsCameraIsChosenOnceOnceItsArcIsKnown) {
	test::SceneFixture match;
	AddBlastJump(match, kClassSoldier, kVictim);
	PlanTuning tuning;
	OpenWorld open;
	test::CountingWorld world(open);
	auto inputsAt = [&](int broadcastTick, int lookaheadTick) {
		PlanInputs plain = match.Inputs(broadcastTick, lookaheadTick);
		return PlanInputs{plain.snapshots, plain.timeline, plain.objective, plain.rigs, world,
		                  plain.tickInterval, broadcastTick, lookaheadTick, plain.captureRadius};
	};
	PlanInputs inputs = inputsAt(1950, 3000);
	JumpPlan plan;
	REQUIRE(FindBlastJump(inputs, kSoldier, 1900, 2100, tuning, plan));
	PlannedScene scene = plan.Scene(inputs, tuning);
	REQUIRE(IsJumpArcKnown(inputs, scene));
	CHECK(!IsJumpArcKnown(inputsAt(1950, scene.endTick - 1), scene));

	// The policy's judgment chooses the camera; the plan of the same jump
	// takes it from there instead of choosing it again.
	long choosing = world.traces;
	JumpCamera chosen = ChooseJumpCamera(inputs, scene, tuning);
	choosing = world.traces - choosing;
	REQUIRE(choosing > 0);
	PlannedRigs judged(tuning);
	world.traces = 0;
	CHECK(judged.JumpSeenShare(inputs, scene) == chosen.seenShare);
	CHECK(world.traces == choosing);
	judged.Begin(scene, 1950);
	world.traces = 0;
	judged.Replan(inputs, scene.endTick);
	long planningJudged = world.traces;

	PlannedRigs unjudged(tuning);
	unjudged.Begin(scene, 1950);
	world.traces = 0;
	unjudged.Replan(inputs, scene.endTick);
	CHECK(world.traces == planningJudged + choosing);
	PlanPose a, b;
	REQUIRE(judged.PoseAt(2100, a));
	REQUIRE(unjudged.PoseAt(2100, b));
	CHECK(a.origin == b.origin);
	CHECK(a.look == b.look);

	// A judgment that reaches the step's budget is left to a later step, and
	// stops within one spot's work past the budget.
	PlanTuning tight = tuning;
	tight.stepTraceBudget = 50;
	PlannedRigs metered(tight);
	metered.BeginStep(world, 1950);
	PlanInputs plain = inputsAt(1950, 3000);
	PlanInputs budgeted{plain.snapshots, plain.timeline,  plain.objective,     plain.rigs,
	                    metered.PlanWorld(world), plain.tickInterval, 1950, 3000, plain.captureRadius,
	                    metered.Traces(world)};
	world.traces = 0;
	CHECK(metered.JumpSeenShare(budgeted, scene) == 0.0f);
	CHECK(metered.BudgetStats().deferredJudgments == 1);
	CHECK(world.traces >= tight.stepTraceBudget);
	CHECK(world.traces < tight.stepTraceBudget + 150);

	// Before the lookahead reaches the arc's end, each plan chooses anew.
	PlannedRigs early(tuning);
	PlanInputs short1 = inputsAt(1950, scene.endTick - 40);
	early.Begin(scene, 1950);
	early.Replan(short1, scene.endTick);
	world.traces = 0;
	early.Begin(scene, 1950);
	early.Replan(short1, scene.endTick);
	CHECK(world.traces >= choosing);
}

namespace {

using test::AddPush;
using test::ChokedWorld;
using test::kGapFrom;
using test::kGapTo;
using test::kPushStart;
using test::kWallX;

// The tick the walkers cross the wall's middle.
int PassageTick() {
	return kPushStart + Ticks((kWallX + 1500.0f) / 300.0f);
}

struct PushWorld {
	test::BoxWorld world = ChokedWorld();
	FreeSpace space{64.0f, 10.0f};
	ChokeMemo chokes;
};

}  // namespace

TEST(PushIsTheMedicGoingThroughTheChokeWithTeammates) {
	test::SceneFixture match;
	AddPush(match, 0.0f, 0);
	match.AddFact(kPushStart + Ticks(4.0f), FactKind::Captured, 2, 0, 4, kTeamRed, 0);
	PlanTuning tuning;
	PushWorld map;
	PlanInputs inputs = match.Inputs(kPushStart, 3000, map.world, map.space, map.chokes);
	PushPlan plan;
	REQUIRE(FindPush(inputs, kTeamRed, 700, 1500, tuning, plan));
	CHECK(plan.team == kTeamRed);
	CHECK(plan.medic == 1);
	CHECK(plan.point == 0);
	CHECK(!plan.byUber);
	// The wall's gap is a choke (with the point's area); the shot starts a
	// second before the medic goes through it.
	REQUIRE(map.chokes.computed);
	auto gap = std::find_if(map.chokes.chokes.begin(), map.chokes.chokes.end(),
	                        [](const Choke &choke) { return choke.radius == 0.0f; });
	REQUIRE(gap != map.chokes.chokes.end());
	CHECK(std::abs(gap->center.x - kWallX) < 100.0f);
	CHECK(gap->center.y > kGapFrom && gap->center.y < kGapTo);
	CHECK(gap->width < 400.0f);
	CHECK(plan.place == gap->center);
	CHECK(std::abs(plan.startTick - (PassageTick() - Ticks(tuning.pushBeforeSeconds))) <= Ticks(0.3f));
	CHECK(plan.end == PushEnd::Capture);
	CHECK(plan.endTick == kPushStart + Ticks(4.0f));
	// BLU owns the point: no push of its own onto it.
	CHECK(!FindPush(inputs, kTeamBlue, 700, 1500, tuning, plan));
}

TEST(PushChokesComeFromTheWorldAloneNotFromThePlayers) {
	test::SceneFixture match;
	AddPush(match, 0.0f, 0);
	PushWorld empty;
	PushWorld known;
	known.space.AddPlayersUpTo(match.Snapshots(), 3000);
	REQUIRE(known.space.PlayerCellCount() > 0);
	PushPlan plan;
	FindPush(match.Inputs(kPushStart, 3000, empty.world, empty.space, empty.chokes), kTeamRed, 700, 1500,
	         PlanTuning{}, plan);
	FindPush(match.Inputs(kPushStart, 3000, known.world, known.space, known.chokes), kTeamRed, 700, 1500,
	         PlanTuning{}, plan);
	// The planning space knowing where the players stood changes nothing.
	REQUIRE(empty.chokes.computed && known.chokes.computed);
	REQUIRE(empty.chokes.chokes.size() == known.chokes.chokes.size());
	for (size_t index = 0; index < empty.chokes.chokes.size(); index++) {
		CHECK(empty.chokes.chokes[index].center == known.chokes.chokes[index].center);
		CHECK(empty.chokes.chokes[index].width == known.chokes.chokes[index].width);
	}
	CHECK(empty.chokes.space->PlayerCellCount() == 0);
}

TEST(PushNeedsATeammateThroughTheChoke) {
	test::SceneFixture match;
	AddPush(match, 0.0f, 0, 1);
	PushWorld map;
	PushPlan plan;
	CHECK(!FindPush(match.Inputs(kPushStart, 3000, map.world, map.space, map.chokes), kTeamRed, 700, 1500,
	                PlanTuning{}, plan));
}

TEST(PushEndsWhenTheTeamTurnsBackOrAWipe) {
	PlanTuning tuning;
	test::SceneFixture turning;
	AddPush(turning, 4.5f, 0);
	PushWorld turningMap;
	PushPlan plan;
	REQUIRE(FindPush(turning.Inputs(kPushStart, 3000, turningMap.world, turningMap.space, turningMap.chokes),
	                 kTeamRed, 700, 1500, tuning, plan));
	CHECK(plan.end == PushEnd::TurnedBack);
	// Back 700 units past the nearest, which was 4.5 s in: about 2.3 s later,
	// seen at the end check's step of 0.25 s.
	CHECK(std::abs(plan.endTick - (kPushStart + Ticks(4.5f + 700.0f / 300.0f))) <= Ticks(0.5f));

	// Turning round 100 units past the choke is no push: nobody went through.
	test::SceneFixture hesitating;
	AddPush(hesitating, (kWallX + 1500.0f + 100.0f) / 300.0f, 0);
	PushWorld hesitatingMap;
	CHECK(!FindPush(hesitating.Inputs(kPushStart, 3000, hesitatingMap.world, hesitatingMap.space, hesitatingMap.chokes),
	                kTeamRed, 700, 1500, tuning, plan));

	test::SceneFixture wiped;
	AddPush(wiped, 0.0f, kPushStart + Ticks(4.0f));
	PushWorld wipedMap;
	REQUIRE(FindPush(wiped.Inputs(kPushStart, 3000, wipedMap.world, wipedMap.space, wipedMap.chokes), kTeamRed, 700,
	                 1500, tuning, plan));
	CHECK(plan.end == PushEnd::Wipe);
	CHECK(std::abs(plan.endTick - (kPushStart + Ticks(4.0f))) <= Ticks(0.3f));

	test::SceneFixture longest;
	AddPush(longest, 0.0f, 0);
	PushWorld longestMap;
	REQUIRE(FindPush(longest.Inputs(kPushStart, 3000, longestMap.world, longestMap.space, longestMap.chokes),
	                 kTeamRed, 700, 1500, tuning, plan));
	CHECK(plan.end == PushEnd::Longest);
	CHECK(plan.endTick == plan.startTick + Ticks(tuning.pushMaxSeconds));
}

TEST(PushGoesOnWhenAnEnemyRespawnsFarAway) {
	test::SceneFixture match;
	AddPush(match, 0.0f, 0);
	// A third BLU player respawns 2700 units behind the point 2 s into the
	// push: the middle of all enemies jumps by 900 units, the middle of the
	// enemies near the push stays.
	for (int tick = 500; tick <= 3000; tick += test::SceneFixture::kSampleTicks) {
		PlayerSample sample;
		sample.tick = tick;
		sample.origin = {2900.0f, 0.0f, 0.0f};
		sample.team = kTeamBlue;
		sample.playerClass = kClassSoldier;
		sample.alive = tick >= kPushStart + Ticks(2.0f);
		match.AddSample(7, sample);
	}
	PlanTuning tuning;
	PushWorld map;
	PushPlan plan;
	REQUIRE(FindPush(match.Inputs(kPushStart, 3000, map.world, map.space, map.chokes), kTeamRed, 700, 1500, tuning,
	                 plan));
	CHECK(plan.end == PushEnd::Longest);
}

TEST(PushCameraFliesFromBehindTheMedicOverThePushersIntoTheOverview) {
	test::SceneFixture match;
	AddPush(match, 0.0f, 0);
	PlanTuning tuning;
	PushWorld map;
	PushPlan plan;
	REQUIRE(FindPush(match.Inputs(kPushStart, 3000, map.world, map.space, map.chokes), kTeamRed, 700, 1500, tuning,
	                 plan));
	PlanInputs inputs = match.Inputs(plan.startTick, 3000, map.world, map.space, map.chokes);
	PlannedScene scene = plan.Scene();
	SceneMemory memory;
	std::vector<PlanTarget> targets = PushTargets(inputs, scene, memory, plan.startTick, plan.startTick, tuning);
	REQUIRE(targets.size() == 1);
	PlayerSample medic;
	REQUIRE(inputs.snapshots.GetInterpolated(1, plan.startTick, medic));
	Vec3 behind = medic.origin + Vec3{-tuning.pushBack, 0.0f, kRigViewHeight - 4.0f + tuning.pushUp};
	CHECK(Distance(targets[0].origin, behind) < 70.0f);  // towards the point, which lies off the medic's line
	CHECK(!memory.hasSpot);

	// It looks ahead of the medic, along his way.
	CHECK(targets[0].look.x > medic.origin.x + tuning.pushLookAhead * 0.9f);

	// Half way through the pushers: as low as it started, further forward.
	int half = plan.startTick + inputs.Ticks(tuning.pushFlyoverSeconds / 2.0f);
	targets = PushTargets(inputs, scene, memory, half, half, tuning);
	CHECK(std::abs(targets[0].origin.z - behind.z) < 1.0f);
	CHECK(targets[0].origin.x > behind.x);

	// After the flight: the overview spot, not higher than its pitch allows.
	int later = plan.startTick + inputs.Ticks(tuning.pushFlyoverSeconds) + 4;
	targets = PushTargets(inputs, scene, memory, later, later, tuning);
	CHECK(memory.hasSpot);
	CHECK(Distance(targets[0].origin, memory.spot) < 200.0f);
	Vec3 down = memory.spot - memory.spotCenter;
	float flat = std::sqrt(down.x * down.x + down.y * down.y);
	CHECK(std::atan2(down.z, flat) <= DegToRad(tuning.pushOverviewPitch) + 0.01f);
	CHECK(Length(down) <= tuning.pushOverviewDistance + 1.0f);
}

TEST(AJumpCameraStaysWithinItsLongestDistance) {
	test::SceneFixture match;
	AddBlastJump(match, kClassSoldier, kVictim);
	PlanTuning tuning;
	tuning.jumpMaxDistance = 500.0f;
	PlanInputs inputs = match.Inputs(1950, 3000);
	JumpPlan plan;
	REQUIRE(FindBlastJump(inputs, kSoldier, 1900, 2100, tuning, plan));
	JumpCamera camera = ChooseJumpCamera(inputs, plan.Scene(inputs, tuning), tuning);
	REQUIRE(camera.hasArc);
	Vec3 offset = camera.spot - camera.center;
	CHECK(std::sqrt(offset.x * offset.x + offset.y * offset.y) <= tuning.jumpMaxDistance + 1.0f);
}

namespace {

// A causal wide rig pulled in to 316 units from its look point, and one
// player near it, over ticks 0 to 1200.
void AddPulledInWideRig(Rigs &causal, Snapshots &snapshots) {
	causal.State(kRigWide).running = true;
	causal.State(kRigWide).origin = {-300.0f, 0.0f, 200.0f};
	causal.State(kRigWide).look = {0.0f, 0.0f, 100.0f};
	for (int tick = 0; tick <= 1200; tick += 4) {
		causal.Record(kRigWide, tick);
		PlayerSample sample;
		sample.tick = tick;
		sample.origin = {100.0f, 50.0f, 0.0f};
		sample.team = kTeamRed;
		sample.alive = true;
		snapshots.Add(1, sample);
	}
}

}  // namespace

TEST(AWideCameraStaysWideOrThereIsNoWideShot) {
	MapInfo map;
	map.name = "cp_constructed";
	Snapshots snapshots;
	Timeline timeline;
	Objective objective(map);
	Rigs causal;
	AddPulledInWideRig(causal, snapshots);
	PlanTuning tuning;
	PlannedScene wide;
	wide.type = PlannedRigType::Wide;

	// In the open: at least wideMinDistance from its look point.
	test::BoxWorld open({-3000.0f, -3000.0f, 0.0f}, {3000.0f, 3000.0f, 2000.0f});
	PlanInputs inputs{snapshots, timeline, objective, causal, open, test::SceneFixture::kInterval, 400, 1066, 700.0f};
	SceneMemory memory;
	std::vector<PlanTarget> targets = WideTargets(inputs, memory, 400, 400, tuning);
	REQUIRE(targets.size() == 1);
	REQUIRE(targets[0].valid);
	CHECK(Distance(targets[0].origin, targets[0].look) >= tuning.wideMinDistance * 0.99f);

	// In a room too small for that: no wide shot.
	test::BoxWorld small({-500.0f, -500.0f, 0.0f}, {500.0f, 500.0f, 400.0f});
	PlanInputs cramped{snapshots, timeline, objective, causal, small, test::SceneFixture::kInterval, 400, 1066,
	                   700.0f};
	SceneMemory none;
	targets = WideTargets(cramped, none, 400, 400, tuning);
	REQUIRE(targets.size() == 1);
	CHECK(!targets[0].valid);
	CHECK(WorldSpotQuality(cramped, wide, tuning) == 0.0f);
}

TEST(ThePointRigStandsBehindTheCappersLookingWhereTheEnemiesComeFrom) {
	// A single point (as on koth) held by BLU: RED caps it from -x, BLU comes
	// from +x.
	test::SceneFixture match;
	match.AddObjective(0, kTeamBlue);
	for (int client = 1; client <= 3; client++) {
		match.AddWalker(client, kTeamRed, kClassSoldier, {-200.0f, static_cast<float>(client) * 50.0f, 0.0f},
		                {1.0f, 0.0f, 0.0f}, 0.0f, 0, 0, 2000);
	}
	match.AddWalker(4, kTeamBlue, kClassSoldier, {1500.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.0f, 0, 0, 2000);
	PlanTuning tuning;
	PlanInputs inputs = match.Inputs(400, 1066);
	PlannedScene scene;
	scene.type = PlannedRigType::Point;
	scene.point = 0;
	SceneMemory memory;
	std::vector<PlanTarget> targets = PointTargets(inputs, scene, memory, 400, 400, tuning);
	REQUIRE(targets.size() == 1);
	REQUIRE(targets[0].valid);
	CHECK(memory.team == kTeamRed);
	// Behind the cappers (at x -200), low, looking towards +x.
	CHECK(targets[0].origin.x < -200.0f - tuning.pointBack * 0.9f);
	CHECK(std::abs(targets[0].origin.z - (kRigViewHeight - 4.0f + tuning.pointUp)) < 1.0f);
	CHECK(targets[0].look.x > targets[0].origin.x + 400.0f);
}

TEST(OnANeutralPointOnlyTheTwoTeamsCountAsCappers) {
	// Players of a team number out of range (the stores take any int) next
	// to a neutral point count for neither team: the one BLU player there
	// is the capping team.
	test::SceneFixture match;
	for (int client = 1; client <= 12; client++) {
		match.AddWalker(client, 9, kClassSoldier, {static_cast<float>(client) * 10.0f, 0.0f, 0.0f},
		                {1.0f, 0.0f, 0.0f}, 0.0f, 0, 0, 2000);
	}
	match.AddWalker(13, kTeamBlue, kClassSoldier, {0.0f, 200.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.0f, 0, 0, 2000);
	PlannedScene scene;
	scene.type = PlannedRigType::Point;
	scene.point = 0;
	SceneMemory memory;
	PointTargets(match.Inputs(400, 1066), scene, memory, 400, 400, PlanTuning{});
	CHECK(memory.team == kTeamBlue);
}
