// Copyright 2026 ETF2L Contributors, Dave
//
// The policy's candidates and decisions on a tiny constructed scene in an
// open world: two red and two blue players next to control point 0, which a
// map camera sees.
#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "causal_settings.h"
#include "director/director.h"
#include "director/policy_context.h"
#include "director/policy_shot_modes.h"
#include "test.h"

using namespace director;

namespace {

constexpr int kSceneEndTick = 4000;
constexpr int kRedSoldier = 1;
constexpr int kRedMedic = 2;
constexpr int kBlueSoldier = 3;
constexpr int kBlueScout = 4;

MapInfo SceneMap() {
	MapInfo map;
	map.name = "scene";
	for (int index = 0; index < 3; index++) {
		ControlPoint point;
		point.index = index;
		point.position = {2000.0f * static_cast<float>(index), 0.0f, 0.0f};
		map.points.push_back(point);
	}
	// Above and behind point 0, looking at it.
	MapCamera camera;
	camera.origin = {0.0f, -500.0f, 200.0f};
	camera.angles = {15.0f, 90.0f, 0.0f};
	camera.point = 0;
	map.cameras.push_back(camera);
	return map;
}

void AddPlayer(Director &director, int client, int team, int playerClass, Vec3 origin) {
	for (int tick = 0; tick <= kSceneEndTick; tick += 33) {
		PlayerSample sample;
		sample.tick = tick;
		sample.origin = origin;
		sample.team = team;
		sample.playerClass = playerClass;
		sample.alive = true;
		sample.onGround = true;
		director.GetSnapshots().Add(client, sample);
	}
}

// The scene with objective samples whose contested point is contestedPoint;
// red owns point 0, blue point 2.
void BuildScene(Director &director, int contestedPoint) {
	AddPlayer(director, kRedSoldier, kTeamRed, kClassSoldier, {-100.0f, 0.0f, 0.0f});
	AddPlayer(director, kRedMedic, kTeamRed, kClassMedic, {-150.0f, 50.0f, 0.0f});
	AddPlayer(director, kBlueSoldier, kTeamBlue, kClassSoldier, {100.0f, 0.0f, 0.0f});
	AddPlayer(director, kBlueScout, kTeamBlue, kClassScout, {150.0f, -50.0f, 0.0f});

	ObjectiveSample objective;
	objective.contestedPoint = contestedPoint;
	objective.frontlinePoint = contestedPoint;
	objective.roundActive = true;
	objective.owners[0] = kTeamRed;
	objective.owners[2] = kTeamBlue;
	director.GetObjective().AddSample(objective);
}

Fact MakeFact(int tick, FactKind kind, int actor, int affected, int point, int team) {
	Fact fact;
	fact.Set(tick, kind, actor, affected, 0, point, team);
	return fact;
}

}  // namespace

TEST(ForcedCandidatesFrameKillsMedicDeathsUbersAndCaptures) {
	OpenWorld world;
	Director director(SceneMap(), CausalSettings());
	BuildScene(director, kNoPoint);
	const int broadcastTick = 1900;
	const int eventTick = 2000;
	PolicyContext context(director, world, broadcastTick);
	PolicyInput input = director.DescribeCurrentShot(broadcastTick);
	const float untilEvent = 100.0f * director.TickInterval();
	Candidate candidate;

	Fact kill = MakeFact(eventTick, FactKind::Kill, kRedSoldier, kBlueSoldier, kNoPoint, kTeamRed);
	REQUIRE(BuildForcedCandidate(context, kill, broadcastTick, input, candidate));
	CHECK(candidate.kind == ShotKind::FirstPerson);
	CHECK(candidate.target == kRedSoldier);
	CHECK(candidate.target2 == kBlueSoldier);
	CHECK(candidate.score == kPriorityKill);
	CHECK(candidate.eventTick == eventTick);
	CHECK(candidate.duration == untilEvent + kKillTailSeconds);
	CHECK(candidate.reason == "kill");
	CHECK(!BuildForcedCandidate(context, kill, 1990, input, candidate));

	Fact medicKill = MakeFact(eventTick, FactKind::Kill, kBlueSoldier, kRedMedic, kNoPoint, kTeamBlue);
	CHECK(!BuildForcedCandidate(context, medicKill, broadcastTick, input, candidate));

	Fact medicDeath = MakeFact(eventTick, FactKind::MedicDeath, kBlueSoldier, kRedMedic, kNoPoint, kTeamBlue);
	REQUIRE(BuildForcedCandidate(context, medicDeath, broadcastTick, input, candidate));
	CHECK(candidate.kind == ShotKind::FirstPerson);
	CHECK(candidate.target == kRedMedic);
	CHECK(candidate.target2 == kBlueSoldier);
	CHECK(candidate.score == kPriorityMedicDeath);
	CHECK(candidate.reason == "medic_death");

	Fact uber = MakeFact(eventTick, FactKind::UberDeploy, kRedMedic, kRedSoldier, kNoPoint, kTeamRed);
	REQUIRE(BuildForcedCandidate(context, uber, broadcastTick, input, candidate));
	CHECK(candidate.target == kRedSoldier);
	CHECK(candidate.score == kPriorityUber);
	CHECK(candidate.duration == untilEvent + kUberSeconds);
	CHECK(candidate.reason == "uber");

	Fact block = MakeFact(eventTick, FactKind::CapBlocked, kBlueSoldier, 0, 0, kTeamBlue);
	REQUIRE(BuildForcedCandidate(context, block, broadcastTick, input, candidate));
	CHECK(candidate.kind == ShotKind::Fixed);
	CHECK(candidate.camera == 0);
	CHECK(candidate.score == kPriorityCapture);
	CHECK(candidate.duration == untilEvent + kCaptureShotSeconds);
	CHECK(candidate.reason == "cap_blocked");

	// A lone capture of point 1, far from everyone, while the defenders
	// still own point 2, is left to the fillers.
	Fact loneCapture = MakeFact(eventTick, FactKind::CapStart, 0, 0, 1, kTeamRed);
	CHECK(!IsCaptureWorthShowing(context, loneCapture, input));
	CHECK(!BuildForcedCandidate(context, loneCapture, broadcastTick, input, candidate));
	Fact pointCapture = MakeFact(eventTick, FactKind::CapStart, 0, 0, 0, kTeamBlue);
	CHECK(IsCaptureWorthShowing(context, pointCapture, input));
}

TEST(FillersFollowTheMostInterestingPlayerOrTheFight) {
	OpenWorld world;
	const int broadcastTick = 1000;
	{
		Director director(SceneMap(), CausalSettings());
		BuildScene(director, kNoPoint);
		Fact damage;
		damage.Set(broadcastTick + 10, FactKind::Damage, kBlueScout, kRedSoldier, 100, kNoPoint, kTeamBlue);
		director.GetTimeline().Add(damage);

		director.DirectAt(broadcastTick, world);
		const CurrentShot &current = director.Current();
		REQUIRE(current.has);
		CHECK(current.shot.kind == ShotKind::FirstPerson);
		CHECK(current.shot.target == kBlueScout);
		CHECK(current.shot.reason == "action");
		CHECK(current.shot.duration == static_cast<float>(director.SecondsToTicks(4.0f)) * director.TickInterval());
		CHECK(current.startTick == broadcastTick);
		CHECK(director.GetPolicy().FirstPersonStreak() == 1);
		REQUIRE(director.GetPolicy().HistoryCount() == 1);
		CHECK(director.GetPolicy().History(0).target == kBlueScout);

		// The shot runs its course.
		director.DirectAt(broadcastTick + director.SecondsToTicks(kDirectorIntervalSeconds), world);
		CHECK(director.Current().startTick == broadcastTick);
		CHECK(director.GetPolicy().HistoryCount() == 1);
	}
	{
		// Both teams gather at the contested point: the point's camera.
		Director director(SceneMap(), CausalSettings());
		BuildScene(director, 0);
		director.DirectAt(broadcastTick, world);
		const CurrentShot &current = director.Current();
		REQUIRE(current.has);
		CHECK(current.shot.kind == ShotKind::Fixed);
		CHECK(current.camera == 0);
		CHECK(current.shot.reason == "point_overview");
		CHECK(current.score == kPriorityFightOverview);
		CHECK(director.GetPolicy().LastWideTick() == broadcastTick);
		CHECK(director.GetPolicy().FirstPersonStreak() == 0);
	}
}

TEST(TheDirectorCutsToAKillAheadOfIt) {
	OpenWorld world;
	Director director(SceneMap(), CausalSettings());
	BuildScene(director, kNoPoint);
	const int killTick = 2000;
	director.GetTimeline().Add(MakeFact(killTick, FactKind::Kill, kRedSoldier, kBlueScout, kNoPoint, kTeamRed));

	int killShotTick = 0;
	int stepTicks = director.SecondsToTicks(kDirectorIntervalSeconds);
	for (int tick = 1000; tick <= killTick && killShotTick == 0; tick += stepTicks) {
		director.DirectAt(tick, world);
		if (director.Current().eventTick == killTick) {
			killShotTick = tick;
		}
	}

	REQUIRE(killShotTick != 0);
	PolicyInput input = director.DescribeCurrentShot(killShotTick);
	CHECK(killTick - killShotTick <= MaxLeadTicks(input));
	CHECK(!IsTooLate(killTick, killShotTick, kKillLatestLeadSeconds, director.TickInterval()));
	CHECK(director.Current().shot.kind == ShotKind::FirstPerson);
	CHECK(director.Current().shot.target == kRedSoldier);
	CHECK(director.Current().shot.reason == "kill");
	CHECK(director.GetPolicy().LastForcedFactTick() == killTick);
}

TEST(AReplayFromTickZeroCountsItsFirstCut) {
	OpenWorld world;
	Director director(SceneMap(), CausalSettings());
	BuildScene(director, kNoPoint);
	CHECK(director.DirectReplay(0, 16, world) == 1);
	CHECK(director.Current().has);
	CHECK(director.Current().startTick == 0);
}

TEST(AForcedFactAtTickZeroMakesAShot) {
	OpenWorld world;
	Director director(SceneMap(), CausalSettings());
	BuildScene(director, kNoPoint);
	director.GetTimeline().Add(MakeFact(0, FactKind::UberDeploy, kRedMedic, kRedSoldier, kNoPoint, kTeamRed));
	CHECK(!director.GetPolicy().HasForcedFact());
	director.DirectAt(0, world);
	CHECK(director.Current().shot.reason == "uber");
	CHECK(director.Current().eventTick == 0);
	CHECK(director.GetPolicy().HasForcedFact());
	CHECK(director.GetPolicy().LastForcedFactTick() == 0);
}

namespace {

constexpr int kUberTick = 1000;

// With planned rigs: RED's medic ubers a soldier at kUberTick and walks onto
// BLU's point 0 with three teammates at 300 u/s from 1500 units away; RED
// starts capturing it 3 s later, a RED soldier damaging a defender 4 s after
// the uber. With capturedAfter > 0 RED captures the point that many seconds
// after the uber, which ends the push. Without withCapStart RED's capture
// start is left out, so nothing cuts away from the uber's shot before the
// push.
void BuildUberPush(Director &director, float capturedAfter, bool withCapStart = true) {
	for (int client = 1; client <= 4; client++) {
		for (int tick = 0; tick <= kSceneEndTick; tick += 4) {
			float seconds = tick > kUberTick ? static_cast<float>(tick - kUberTick) * director.TickInterval() : 0.0f;
			PlayerSample sample;
			sample.tick = tick;
			sample.origin = {-1500.0f + 300.0f * std::min(seconds, 1450.0f / 300.0f),
			                 static_cast<float>(client) * 60.0f, 0.0f};
			sample.team = kTeamRed;
			sample.playerClass = client == kRedMedic ? kClassMedic : kClassSoldier;
			sample.alive = true;
			sample.onGround = true;
			director.GetSnapshots().Add(client, sample);
		}
	}
	for (int client = 5; client <= 6; client++) {
		AddPlayer(director, client, kTeamBlue, kClassSoldier, {200.0f, static_cast<float>(client) * 60.0f, 0.0f});
	}
	ObjectiveSample objective;
	objective.contestedPoint = 0;
	objective.frontlinePoint = 0;
	objective.roundActive = true;
	objective.owners[0] = kTeamBlue;
	director.GetObjective().AddSample(objective);

	director.GetTimeline().Add(MakeFact(kUberTick, FactKind::UberDeploy, kRedMedic, kRedSoldier, kNoPoint, kTeamRed));
	director.GetTimeline().Add(
	    MakeFact(kUberTick + director.SecondsToTicks(4.0f), FactKind::Damage, kRedSoldier, 5, kNoPoint, kTeamRed));
	if (withCapStart) {
		director.GetTimeline().Add(
		    MakeFact(kUberTick + director.SecondsToTicks(3.0f), FactKind::CapStart, kRedSoldier, 0, 0, kTeamRed));
	}
	if (capturedAfter > 0.0f) {
		director.GetTimeline().Add(
		    MakeFact(kUberTick + director.SecondsToTicks(capturedAfter), FactKind::Captured, kRedSoldier, 0, 0, kTeamRed));
	}
}

// The shots the director cuts to from shortly before the uber until 12 s
// after it: (broadcast tick, reason) pairs.
std::vector<std::pair<int, std::string>> CutsAroundUber(Director &director, const World &world) {
	std::vector<std::pair<int, std::string>> cuts;
	int stepTicks = director.SecondsToTicks(kDirectorIntervalSeconds);
	int startTick = -1;
	for (int tick = kUberTick - 100; tick <= kUberTick + director.SecondsToTicks(12.0f); tick += stepTicks) {
		director.DirectAt(tick, world);
		if (director.Current().has && director.Current().startTick != startTick) {
			startTick = director.Current().startTick;
			cuts.emplace_back(tick, director.Current().shot.reason);
		}
	}
	return cuts;
}

}  // namespace

TEST(APushThatStartsWithAnUberIsShownAfterTheUbersShot) {
	OpenWorld world;
	Settings settings;
	settings.plannedRigs = true;
	Director director(SceneMap(), settings);
	BuildUberPush(director, 0.0f);
	std::vector<std::pair<int, std::string>> cuts = CutsAroundUber(director, world);

	REQUIRE(!cuts.empty());
	CHECK(cuts.front().second == "uber");
	// The first cut once the uber's shot is over (kUberSeconds after the
	// uber, whatever came between) goes to the push.
	int uberShotEnd = kUberTick + director.SecondsToTicks(kUberSeconds);
	auto push = std::find_if(cuts.begin(), cuts.end(),
	                         [uberShotEnd](const std::pair<int, std::string> &cut) { return cut.first >= uberShotEnd; });
	REQUIRE(push != cuts.end());
	CHECK(push->second == "push");
	CHECK(push->first - uberShotEnd <= director.SecondsToTicks(kDirectorIntervalSeconds));
	CHECK(director.Current().shot.rig == PlannedRigIndex(PlannedRigType::Push));
	CHECK(director.Current().shot.target == kRedMedic);
}

TEST(ThePushOfTheUberingMedicTakesOverTheUbersShotAtItsStart) {
	OpenWorld world;
	Settings settings;
	settings.plannedRigs = true;
	Director director(SceneMap(), settings);
	BuildUberPush(director, 0.0f, false);
	std::vector<std::pair<int, std::string>> cuts = CutsAroundUber(director, world);

	// The uber's shot, then straight to the push, long before the uber's
	// shot would end.
	REQUIRE(cuts.size() >= 2);
	CHECK(cuts[0].second == "uber");
	CHECK(cuts[1].second == "push");
	CHECK(cuts[1].first < kUberTick + director.SecondsToTicks(kUberSeconds) - director.SecondsToTicks(2.0f));
	// The medic walks onto the point's area (capture radius) 800 units
	// after the uber at 300 u/s; the push starts pushBeforeSeconds before.
	PlanTuning tuning;
	int pushStart = kUberTick + director.SecondsToTicks(800.0f / 300.0f - tuning.pushBeforeSeconds);
	CHECK(std::abs(cuts[1].first - pushStart) <= director.SecondsToTicks(kDirectorIntervalSeconds + 0.3f));
}

TEST(ACaptureNeverCutsAPushShot) {
	OpenWorld world;
	Settings settings;
	settings.plannedRigs = true;
	Director director(SceneMap(), settings);
	BuildUberPush(director, 0.0f, false);
	// RED starts capturing 5 s after the uber, well after the push shot's
	// cut protection.
	director.GetTimeline().Add(
	    MakeFact(kUberTick + director.SecondsToTicks(5.0f), FactKind::CapStart, kRedSoldier, 0, 0, kTeamRed));
	std::vector<std::pair<int, std::string>> cuts = CutsAroundUber(director, world);

	auto push = std::find_if(cuts.begin(), cuts.end(),
	                         [](const std::pair<int, std::string> &cut) { return cut.second == "push"; });
	REQUIRE(push != cuts.end());
	for (auto cut = push; cut != cuts.end(); ++cut) {
		CHECK(cut->second != "cap_start");
	}
}

TEST(APushThatIsOverWhenTheUbersShotEndsGetsNoPushShot) {
	OpenWorld world;
	Settings settings;
	settings.plannedRigs = true;
	Director director(SceneMap(), settings);
	// Captured 6 s after the uber, before the uber's shot ends.
	BuildUberPush(director, 6.0f);
	for (const std::pair<int, std::string> &cut : CutsAroundUber(director, world)) {
		CHECK(cut.second != "push");
	}
}

TEST(TheRolloutsHalvesCutWhereTheirLengthsSay) {
	OpenWorld world;
	Settings settings;
	settings.plannedRigs = true;
	Director director(SceneMap(), settings);
	const int roundStart = 1000;
	const int live = roundStart + director.SecondsToTicks(5.0f);
	// RED's medic walks onto the neutral point 0 from 3000 units away, BLU's
	// from 2000, from the round going live on.
	for (int client : {kRedMedic, kBlueScout}) {
		bool isRed = client == kRedMedic;
		for (int tick = 0; tick <= kSceneEndTick; tick += 4) {
			float seconds = tick > live ? static_cast<float>(tick - live) * director.TickInterval() : 0.0f;
			PlayerSample sample;
			sample.tick = tick;
			sample.origin = {isRed ? -3000.0f + 300.0f * seconds : 2000.0f - 300.0f * seconds, 0.0f, 0.0f};
			sample.team = isRed ? kTeamRed : kTeamBlue;
			sample.playerClass = kClassMedic;
			sample.alive = true;
			sample.onGround = true;
			director.GetSnapshots().Add(client, sample);
		}
	}
	ObjectiveSample objective;
	objective.contestedPoint = 0;
	objective.frontlinePoint = 0;
	objective.roundActive = true;
	director.GetObjective().AddSample(objective);
	director.GetTimeline().Add(MakeFact(roundStart, FactKind::RoundStart, 0, 0, kNoPoint, 0));
	director.GetTimeline().Add(MakeFact(live, FactKind::RoundActive, 0, 0, kNoPoint, 0));

	PlanTuning tuning;
	std::vector<std::pair<int, int>> cuts;  // broadcast tick, the rollout half's subject (0: no rollout)
	int stepTicks = director.SecondsToTicks(kDirectorIntervalSeconds);
	int startTick = -1;
	// From the rollout's own cut, 0.6 s after the round start.
	int firstTick = roundStart + director.SecondsToTicks(tuning.rolloutCutDelaySeconds) + stepTicks;
	for (int tick = firstTick; tick <= live + director.SecondsToTicks(14.0f); tick += stepTicks) {
		director.DirectAt(tick, world);
		if (director.Current().has && director.Current().startTick != startTick) {
			startTick = director.Current().startTick;
			bool isRollout = director.Current().shot.rig == PlannedRigIndex(PlannedRigType::Rollout);
			cuts.emplace_back(tick, isRollout ? director.Current().shot.target : 0);
		}
	}
	REQUIRE(cuts.size() >= 3);
	CHECK(cuts[0].second == kRedMedic);   // farther from the neutral point
	CHECK(cuts[1].second == kBlueScout);  // the second team's medic
	CHECK(cuts[2].second == 0);
	// Within one director step of the stated ticks, not a rig's leave ahead
	// early.
	int cut = live + director.SecondsToTicks(tuning.rolloutFirstAfterLiveSeconds);
	CHECK(cuts[1].first >= cut && cuts[1].first - cut <= stepTicks);
	int end = cut + director.SecondsToTicks(tuning.rolloutSecondSeconds);
	CHECK(cuts[2].first >= end - stepTicks && cuts[2].first - end <= stepTicks);
}
