// Copyright 2026 ETF2L Contributors, Dave
//
// The bake (lab/demo_bake.h): the rig poses between the replay's poses, the
// events of the shots and the demo ticks they go into, the simulation time's
// encoding, a short stretch of cp_process_f12 baked and parsed back (skipped
// without the demo, its timeline or the map), and a demo recorded with a
// director running baked and checked (skipped without etf2l-director's
// e2e-director demo).
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <unistd.h>
#include <vector>

#include "director/planned_scene.h"
#include "director/rigs.h"
#include "lab/cut_events.h"
#include "lab/demo_bake.h"
#include "lab/log_file.h"
#include "lab/replay.h"
#include "lab/rig_track.h"
#include "test.h"
#include "test_data.h"
#include "tfdemo/parser.hpp"

using director::Vec3;
using lab::RigPose;
using lab::RigTrack;

namespace {

RigPose Pose(int tick, float x, bool jumped = false) { return {tick, Vec3{x, 0.0f, 0.0f}, Vec3{x, 100.0f, 0.0f}, jumped}; }

lab::ShotEntry Shot(int broadcastTick, const char *kind, int target, int rig = -1) {
	lab::ShotEntry shot;
	shot.broadcastTick = broadcastTick;
	shot.kind = kind;
	shot.target = target;
	shot.rig = rig;
	shot.fov = 90.0;
	return shot;
}


// The director events of a demo: how many, and the server tick and first
// target of the first one.
struct DirectorEvents {
	int count = 0;
	int firstServerTick = 0;
	int firstTarget = 0;
};

class DirectorEventCounter : public tfdemo::DemoHandler {
public:
	void on_game_event(const tfdemo::ParserState &state, const tfdemo::GameEvent &event) override {
		if (event.name() != "hltv_chase" && event.name() != "hltv_fixed") {
			return;
		}
		if (events_.count++ == 0) {
			events_.firstServerTick = state.server_tick();
			events_.firstTarget = event.get_int("target1", 0);
		}
	}
	DirectorEvents events_;
};

DirectorEvents DirectorEventsOf(const std::vector<uint8_t> &demo) {
	tfdemo::DemoParser parser(tfdemo::DemoFile(tfdemo::Bytes::copy(demo.data(), demo.size())));
	DirectorEventCounter counter;
	while (parser.step(counter)) {
	}
	return counter.events_;
}

}  // namespace

TEST(ARigGlidesBetweenPosesAPoseStepApart) {
	RigTrack track({Pose(100, 0.0f), Pose(104, 40.0f)}, 4, 33);
	CHECK_NEAR(track.At(102).origin.x, 20.0, 1e-5);
	CHECK_NEAR(track.At(103).look.x, 30.0, 1e-5);
	CHECK_NEAR(track.At(90).origin.x, 0.0, 1e-5);   // before the first pose: holds it
	CHECK_NEAR(track.At(200).origin.x, 40.0, 1e-5);  // after the last: holds it
	CHECK(track.At(200).teleports == 0);
}

TEST(ARigJumpsAtAJumpedPoseAndTeleports) {
	RigTrack track({Pose(100, 0.0f), Pose(104, 400.0f, true), Pose(108, 440.0f)}, 4, 33);
	CHECK_NEAR(track.At(103).origin.x, 0.0, 1e-5);  // no glide into a jump
	CHECK(track.At(103).teleports == 0);
	CHECK_NEAR(track.At(104).origin.x, 400.0, 1e-5);
	CHECK(track.At(104).teleports == 1);
	CHECK_NEAR(track.At(106).origin.x, 420.0, 1e-5);
}

TEST(ARigBackOnAirTakesItsPoseAPreRollAhead) {
	RigTrack track({Pose(100, 0.0f), Pose(300, 500.0f), Pose(304, 540.0f)}, 4, 33);
	CHECK_NEAR(track.At(266).origin.x, 0.0, 1e-5);  // off air: holds
	CHECK(track.At(266).teleports == 0);
	CHECK_NEAR(track.At(267).origin.x, 500.0, 1e-5);  // 33 ticks before the cut back
	CHECK(track.At(267).teleports == 1);
	CHECK_NEAR(track.At(302).origin.x, 520.0, 1e-5);
}

TEST(RigShotsBecomeChasesOnTheRigEntities) {
	std::map<int, lab::RigEntities> rigs{{103, {953, 954}}, {104, {955, 956}}};
	std::vector<lab::ShotEntry> shots{Shot(200, "rig", 4, 103), Shot(100, "first_person", 3)};
	std::vector<lab::CutEvent> events = lab::CutEvents(shots, rigs, 955);
	REQUIRE(events.size() == 2);
	CHECK(events[0].broadcastTick == 100 && events[0].broadcast.inEye && events[0].broadcast.target1 == 3);
	const director::Broadcast &rig = events[1].broadcast;
	CHECK(!rig.isFixed && rig.target1 == 953 && rig.target2 == 954 && rig.distance == 0 && !rig.inEye);
}

TEST(AFixedShotAfterAFixedShotIsResetByAChase) {
	std::vector<lab::ShotEntry> shots{Shot(100, "fixed", 0), Shot(200, "fixed", 5)};
	std::vector<lab::CutEvent> events = lab::CutEvents(shots, {{104, {955, 956}}}, 955);
	REQUIRE(events.size() == 3);
	CHECK(events[0].broadcast.isFixed);
	CHECK(!events[1].broadcast.isFixed && events[1].broadcast.target1 == 955 && events[1].broadcastTick == 200);
	CHECK(events[2].broadcast.isFixed && events[2].broadcast.target == 5);
}

TEST(EventsGoIntoTheFirstFrameAtOrAfterTheirBroadcastTick) {
	std::vector<lab::FrameTick> frames{{0, 1000}, {1, 1001}, {3, 1004}};
	CHECK(lab::DemoTickOf(990, frames) == 0);
	CHECK(lab::DemoTickOf(1001, frames) == 1);
	CHECK(lab::DemoTickOf(1002, frames) == 3);
	CHECK(lab::DemoTickOf(2000, frames) == 3);
}

TEST(AFollowRigTakesItsSubjectOnlyWhileOnAir) {
	std::vector<lab::FollowSpan> spans =
	    lab::FollowSpans({Shot(100, "rig", 6, 103), Shot(200, "first_person", 2), Shot(300, "rig", 0, 104)});
	CHECK(lab::FollowSubjectAt(spans, 103, 150) == 6);
	CHECK(lab::FollowSubjectAt(spans, 103, 250) == 0);
	CHECK(lab::FollowSubjectAt(spans, 104, 350) == 0);
	CHECK(lab::FollowSubjectAt(spans, 103, 50) == 0);
}

TEST(SimulationTimesRoundTripAsTheEngineEncodesThem) {
	for (int entity : {1, 31, 953}) {
		for (int now : {46969, 47000, 47099, 47100}) {
			for (int ahead : {-20, 0, 5}) {
				int value = lab::SimulationTimeValue(now + ahead, now, entity);
				CHECK(value >= 0 && value < 256);
				CHECK(lab::SimulationTickOf(value, now, entity) == now + ahead);
			}
		}
	}
}

TEST(TheFirstMinuteOfProcessBakesAndParsesBack) {
	std::string demoPath = test::DemosDirectory() + "demostf/1531289-cp_process_f12.dem";
	std::string timelinePath = test::GoldenDirectory() + "1531289-cp_process_f12.timeline.jsonl";
	director::bsp::Result<std::string> mapPath =
	    director::bsp::FindMapFile("cp_process_f12", lab::MapDirectories(lab::DefaultGameDirectory()));
	if (!std::ifstream(demoPath) || !std::ifstream(timelinePath) || !mapPath) {
		SKIP("the cp_process_f12 demo, its timeline or the map is missing");
	}
	std::filesystem::path replayPath =
	    std::filesystem::temp_directory_path() / ("director-tests-bake-" + std::to_string(getpid()) + ".jsonl");
	lab::ReplayOptions options;
	options.timelinePath = timelinePath;
	options.mapPath = *mapPath.value;
	options.outputPath = replayPath.string();
	options.settings.plannedRigs = true;
	lab::RunReplay(options);
	lab::LogFile replay = lab::ReadLogFile(replayPath.string());
	std::filesystem::remove(replayPath);

	std::vector<uint8_t> demo = lab::ReadBinaryFile(demoPath);
	lab::DemoLayout layout = lab::ScanDemo(demo);
	int lastTick = lab::FirstTickOf(replay) + 60 * 66;
	lab::BakePlan plan = lab::PlanBake(replay, {true, lastTick, layout.highestEntity + 1});
	REQUIRE(!plan.rigs.empty());
	lab::BakeResult baked = lab::BakeDemo(demo, plan, layout);
	lab::BakeCheck check = lab::CheckBakedDemo(demo, baked.demo, plan, layout);

	std::printf("  %d events, %d rigs, %d frames checked, largest error %.3f\n", check.events,
	            static_cast<int>(plan.rigs.size()), check.frames, check.maxOriginError);
	CHECK(check.events == static_cast<int>(plan.events.size()));
	CHECK(check.events > 0);
	CHECK(check.rigSamples > 0);
	CHECK(check.maxOriginError < 0.07);
	CHECK(baked.framesInserted > 0);
	CHECK(baked.demo.size() > demo.size());
}

TEST(ABakeKeepsTheDirectorEventsTheDemoWasRecordedWith) {
	std::string demoPath = test::DemosDirectory() + "e2e-director.dem";
	if (!std::ifstream(demoPath)) {
		SKIP("etf2l-director's e2e-director demo is missing");
	}
	std::vector<uint8_t> demo = lab::ReadBinaryFile(demoPath);
	DirectorEvents recorded = DirectorEventsOf(demo);
	REQUIRE(recorded.count > 0);
	lab::DemoLayout layout = lab::ScanDemo(demo);

	// The recorded cut's first shot once more at its tick, then a rig on air
	// to the end, on the entities right above what the demo's entity
	// messages name (the server deletes some of those it never sent).
	const int rig = director::kRigWide;
	const int rigTick = recorded.firstServerTick + 200;
	std::map<int, lab::RigEntities> entities = lab::AssignRigEntities({rig}, layout.highestEntity + 1);
	std::vector<lab::ShotEntry> shots{Shot(recorded.firstServerTick, "first_person", recorded.firstTarget),
	                                  Shot(rigTick, "rig", 0, rig)};
	lab::BakePlan plan;
	plan.rigs.push_back({rig, entities[rig], RigTrack({Pose(rigTick, 0.0f)}, 4, 33)});
	plan.events = lab::CutEvents(shots, entities, entities[rig].camera);
	plan.follows = lab::FollowSpans(shots);
	plan.shots = static_cast<int>(shots.size());

	lab::BakeResult baked = lab::BakeDemo(demo, plan, layout);
	lab::BakeCheck check = lab::CheckBakedDemo(demo, baked.demo, plan, layout);
	CHECK(check.events == static_cast<int>(plan.events.size()));
	CHECK(check.rigSamples > 0);
	CHECK(DirectorEventsOf(baked.demo).count == recorded.count + check.events);
}
