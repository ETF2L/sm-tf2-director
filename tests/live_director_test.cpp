// Copyright 2026 ETF2L Contributors, Dave
//
// The library's live API, which the tf2director extension drives: the rig
// programs stepped with given subjects and sampled apart, the decision before
// the shot goes on air, a map taken after the start, and the replay in one go.
// Each must come out as the replay path the plugin's replay was verified on.
// Also the extension's LiveDirector over it, which the natives call.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <string>

#include "causal_settings.h"
#include "director/director.h"
#include "director/replay.h"
#include "director/rig_programs.h"
#include "director/world.h"
#include "live_director.h"
#include "scene_fixture.h"
#include "test.h"
#include "test_data.h"

using namespace director;

namespace {

std::string TimelinePath() { return test::GoldenDirectory() + "1531289-cp_process_f12.timeline.jsonl"; }

bool Exists(const std::string &path) {
	return static_cast<bool>(std::ifstream(path));
}

std::string TemporaryPath(const char *name) {
	const char *directory = std::getenv("TMPDIR");
	return std::string(directory != nullptr ? directory : "/tmp") + "/" + name;
}

MapInfo ProcessPoints() {
	MapInfo map;
	map.name = "cp_process_f12";
	for (int index = 0; index < 5; index++) {
		ControlPoint point;
		point.index = index;
		map.points.push_back(point);
	}
	return map;
}

std::unique_ptr<Director> LoadedDirector(ReplayInfo &info) {
	auto director = std::make_unique<Director>(ProcessPoints(), CausalSettings());
	REQUIRE(director->LoadTimeline(TimelinePath(), info));
	return director;
}

bool SameSamples(const Rigs &a, const Rigs &b, int tick) {
	for (int rig = 0; rig < kRigCount; rig++) {
		RigSample left;
		RigSample right;
		bool hasLeft = a.GetAt(rig, tick, left);
		if (hasLeft != b.GetAt(rig, tick, right)) {
			return false;
		}
		if (hasLeft && (left.origin != right.origin || left.look != right.look || left.usable != right.usable ||
		                left.jumped != right.jumped)) {
			return false;
		}
	}
	return true;
}

}  // namespace

TEST(LiveRigStepsWithRecordedSubjectsMatchTheReplaySteps) {
	if (!Exists(TimelinePath())) {
		SKIP("the recorded cp_process_f12 timeline is missing");
	}
	ReplayInfo info;
	std::unique_ptr<Director> replayed = LoadedDirector(info);
	std::unique_ptr<Director> live = LoadedDirector(info);
	OpenWorld world;

	float dt = static_cast<float>(kReplayRigStepTicks) * replayed->TickInterval();
	int lastTick = info.firstTick + replayed->SecondsToTicks(30.0f);
	int differing = 0;
	for (int tick = info.firstTick; tick <= lastTick; tick += kReplayRigStepTicks) {
		bool replaySampled = replayed->StepRigs(tick, dt, world);

		RigSubjects subjects;
		for (int client = 1; client <= kMaxPlayers; client++) {
			subjects[static_cast<size_t>(client)] = ReadRecordedSubject(live->GetSnapshots(), client, tick);
		}
		live->StepRigsLive(tick, dt, subjects, world);
		bool liveSampled = live->SampleRigs(tick);

		CHECK(replaySampled == liveSampled);
		differing += replaySampled && !SameSamples(replayed->GetRigs(), live->GetRigs(), tick) ? 1 : 0;
	}
	CHECK(differing == 0);
	CHECK(live->GetRigs().SampleCount(kRigWide) > 50);
}

TEST(DecideThenStartShotMatchesDirectAt) {
	if (!Exists(TimelinePath())) {
		SKIP("the recorded cp_process_f12 timeline is missing");
	}
	ReplayInfo info;
	std::unique_ptr<Director> replayed = LoadedDirector(info);
	std::unique_ptr<Director> live = LoadedDirector(info);
	OpenWorld world;

	int stepTicks = replayed->SecondsToTicks(kDirectorIntervalSeconds);
	int lastTick = info.firstTick + replayed->SecondsToTicks(120.0f);
	int differing = 0;
	int cuts = 0;
	for (int tick = info.firstTick; tick <= lastTick; tick += stepTicks) {
		replayed->DirectAt(tick, world);

		ShotDecision decided = live->Decide(tick, world);
		if (decided.decision != Decision::Keep) {
			live->StartShot(decided.shot, decided.candidate, tick, decided.decision == Decision::Extend);
			cuts += decided.decision == Decision::Cut ? 1 : 0;
		}

		const CurrentShot &left = replayed->Current();
		const CurrentShot &right = live->Current();
		bool same = left.has == right.has && left.startTick == right.startTick && left.endTick == right.endTick &&
		            left.shot.kind == right.shot.kind && left.shot.target == right.shot.target &&
		            left.shot.reason == right.shot.reason;
		differing += same ? 0 : 1;
	}
	CHECK(differing == 0);
	CHECK(cuts > 0);

	live->ForgetCurrentShot();
	CHECK(!live->Current().has);
}

TEST(ALaterMapKeepsTheObjectiveSamples) {
	MapInfo empty;
	empty.name = "cp_process_f12";
	Director director(empty, CausalSettings());
	ObjectiveSample sample;
	sample.tick = 100;
	sample.contestedPoint = 2;
	director.GetObjective().AddSample(sample);
	CHECK(director.GetObjective().PointCount() == 0);

	director.SetMap(ProcessPoints());
	CHECK(director.GetObjective().PointCount() == 5);
	CHECK(director.GetObjective().SampleCount() == 1);
	CHECK(director.GetObjective().ContestedPointAt(150) == 2);
}

namespace {

// A director's stores as test::AddPush fills them, like SceneFixture's.
struct DirectorMatch {
	Director &director;

	void AddSample(int client, const PlayerSample &sample) { director.GetSnapshots().Add(client, sample); }
	void AddFact(int tick, FactKind kind, int actor = 0, int affected = 0, int amount = 0, int team = 0,
	             int point = kNoPoint) {
		Fact fact;
		fact.Set(tick, kind, actor, affected, amount, point, team);
		director.GetTimeline().Add(fact);
	}
	void AddObjective(int tick, int owner) {
		ObjectiveSample sample;
		sample.tick = tick;
		sample.contestedPoint = 0;
		sample.frontlinePoint = 0;
		sample.roundActive = true;
		sample.owners[0] = owner;
		director.GetObjective().AddSample(sample);
	}
};

}  // namespace

TEST(ALaterMapsPointsHaveTheirChokesFound) {
	// The push of planned_scenes_test, the director's planned rigs stepping
	// before the map's point is known, as live, where the plugin sends the
	// points once the objective resource has them.
	MapInfo empty;
	empty.name = "cp_constructed";
	Director director(empty, Settings{});
	director.SetBroadcastDelay(30.0f);  // the lookahead reaches the push's end
	DirectorMatch match{director};
	test::AddPush(match, 0.0f, 0);
	match.AddFact(test::kPushStart + test::SceneFixture::Ticks(4.0f), FactKind::Captured, 2, 0, 4, kTeamRed, 0);
	test::BoxWorld world = test::ChokedWorld();
	PlannedRigs &planned = director.GetPlannedRigs();
	PushPlan plan;
	planned.BeginStep(world, 600);
	CHECK(!FindPush(director.PlanInputsAt(600, world), kTeamRed, 500, 600, planned.Tuning(), plan));
	CHECK(!planned.PlanningChokes()->computed);

	MapInfo map = empty;
	map.points.push_back(ControlPoint{0, Vec3{}, "point"});
	director.SetMap(map);
	planned.BeginStep(world, test::kPushStart);
	REQUIRE(FindPush(director.PlanInputsAt(test::kPushStart, world), kTeamRed, 700, 1500, planned.Tuning(), plan));
	CHECK(plan.medic == 1);
	CHECK(std::abs(plan.place.x - test::kWallX) < 100.0f);

	// The same point again keeps them; a point moved has them found anew.
	size_t found = planned.PlanningChokes()->chokes.size();
	director.SetMap(map);
	CHECK(planned.PlanningChokes()->chokes.size() == found);
	map.points[0].position = {0.0f, 500.0f, 0.0f};
	director.SetMap(map);
	CHECK(planned.PlanningChokes()->chokes.empty());
	planned.BeginStep(world, test::kPushStart + 17);
	FindPush(director.PlanInputsAt(test::kPushStart + 17, world), kTeamRed, 700, 1500, planned.Tuning(), plan);
	REQUIRE(!planned.PlanningChokes()->chokes.empty());
	CHECK(planned.PlanningChokes()->chokes[0].center == map.points[0].position);
}

TEST(TheReplayInOneGoWritesTheSameLinesAsItsSteps) {
	if (!Exists(TimelinePath())) {
		SKIP("the recorded cp_process_f12 timeline is missing");
	}
	OpenWorld world;
	auto director = std::make_unique<Director>(ProcessPoints(), CausalSettings());
	ReplayRun run;
	CHECK(RunReplay(*director, TimelinePath() + ".missing", TemporaryPath("never.jsonl"), 0, world, run) ==
	      ReplayResult::CannotRead);

	std::string outputPath = TemporaryPath("director-live-replay-test.jsonl");
	REQUIRE(RunReplay(*director, TimelinePath(), outputPath, 7, world, run) == ReplayResult::Done);
	std::ifstream output(outputPath);
	int rigLines = 0;
	int shotLines = 0;
	std::string line;
	while (std::getline(output, line)) {
		rigLines += line.rfind("{\"type\":\"rig\"", 0) == 0 ? 1 : 0;
		shotLines += line.rfind("{\"type\":\"shot\",\"tick\":7,", 0) == 0 ? 1 : 0;
	}
	std::remove(outputPath.c_str());
	CHECK(run.info.facts > 0);
	CHECK(run.rigSamples > 0);
	CHECK(rigLines > run.rigSamples);
	CHECK(run.cuts > 0);
	CHECK(shotLines >= run.cuts);
}

TEST(TheLiveDirectorNeedsAResetForEveryMethod) {
	// The natives' contract: every one but TF2Director_Reset is a native
	// error without a director, the getters too.
	tf2director::LiveDirector live;
	OpenWorld world;
	tf2director::PlannedShot planned;
	Vec3 origin;
	Vec3 look;
	auto throwsNoDirector = [](auto call) {
		try {
			call();
		} catch (const tf2director::UsageError &error) {
			return std::string(error.what()).rfind("no director yet", 0) == 0;
		}
		return false;
	};
	CHECK(throwsNoDirector([&] { live.SetRigSubject(1, RigSubject{}); }));
	CHECK(throwsNoDirector([&] { live.PoseOf(kRigWide); }));
	CHECK(throwsNoDirector([&] { live.GetPlannedShot(planned); }));
	CHECK(throwsNoDirector([&] { live.PlannedPoseAt(10, origin, look); }));
	CHECK(throwsNoDirector([&] { live.GetStepTimes(); }));
	CHECK(throwsNoDirector([&] { live.StartShot(10); }));
	CHECK(throwsNoDirector([&] { live.CloseLog(); }));
	CHECK(throwsNoDirector([&] { live.StepRigs(10, 0.015f, world); }));

	live.Reset("cp_test", 0.015f);
	live.SetRigSubject(1, RigSubject{});
	CHECK(!live.PoseOf(kRigWide).running);
	CHECK(!live.GetPlannedShot(planned));
	CHECK(!live.PlannedPoseAt(10, origin, look));
	CHECK(live.GetStepTimes().steps == 0);
}

TEST(ClosingTheLiveLogTellsWhetherItWasWrittenWhole) {
	if (!Exists("/dev/full")) {
		SKIP("there is no /dev/full to fill");
	}
	tf2director::LiveDirector live;
	live.Reset("cp_test", 0.015f);
	CHECK(live.CloseLog());  // none was opened

	TimelineLogWriter &log = live.Get().Log();
	REQUIRE(log.OpenAt("/dev/full"));
	for (int line = 0; line < 1000; line++) {
		log.WriteLine(RecordingLine(line, 0.0f, 0.015f, "cp_test", "full.dem"));
	}
	CHECK(!live.CloseLog());
	CHECK(!live.CloseLog());  // still the log opened last

	std::string path = TemporaryPath("director-live-log-test.jsonl");
	REQUIRE(log.OpenAt(path));
	log.WriteLine(RecordingLine(0, 0.0f, 0.015f, "cp_test", "whole.dem"));
	CHECK(live.CloseLog());
	std::remove(path.c_str());
}
