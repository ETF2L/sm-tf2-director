// Copyright 2026 ETF2L Contributors, Dave
//
// The timeline log: SourceMod's float formatting, the plugin's shot and rig
// lines, and a real recorded timeline read into the stores.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include "causal_settings.h"
#include "director/director.h"
#include "director/replay.h"
#include "director/timeline_log.h"
#include "director/world.h"
#include "test.h"
#include "test_data.h"

using namespace director;

namespace {

std::string DemoDirectory() { return test::DemosDirectory() + "demostf/"; }

const char *const kTimeline = "1531289-cp_process_f12.timeline.jsonl";

// A log of the lines in the temporary directory; returns its path.
std::string WriteLog(const char *name, const std::vector<std::string> &lines) {
	const char *directory = std::getenv("TMPDIR");
	std::string path = std::string(directory != nullptr ? directory : "/tmp") + "/" + name;
	std::ofstream file(path, std::ios::binary | std::ios::trunc);
	for (const std::string &line : lines) {
		file << line << '\n';
	}
	return path;
}

std::string RecordingWith(const std::string &tickInterval) {
	return "{\"type\":\"recording\",\"tick\":100,\"delay\":10.0,\"tick_interval\":" + tickInterval +
	       ",\"map\":\"cp_test\",\"file\":\"demos/test.dem\"}";
}

}  // namespace

TEST(FloatsFormatAsSourceModTruncates) {
	CHECK(FormatPawnFloat(0.015f, 6) == "0.014999");
	CHECK(FormatPawnFloat(4.7949998f, 2) == "4.79");
	CHECK(FormatPawnFloat(4.0f, 2) == "4.00");
	CHECK(FormatPawnFloat(-0.4f, 0) == "-0");
	CHECK(FormatPawnFloat(-0.0f, 0) == "0");
	CHECK(FormatPawnFloat(0.0f, 1) == "0.0");
	CHECK(FormatPawnFloat(-560.7f, 0) == "-560");
	CHECK(FormatPawnFloat(90.0f, 0) == "90");
	CHECK(FormatPawnFloat(1024.0f, 0) == "1024");
	CHECK(FormatPawnFloat(0.5f, 0) == "0");
}

TEST(ShotAndRigLinesMatchThePluginsReplay) {
	// Lines of 1531289-cp_process_f12.timeline.jsonl.replay.jsonl.
	const float tickInterval = 0.015f;

	Shot airKill;
	float untilEvent = TicksToSecondsAhead(47190, 47037, tickInterval);
	airKill.SetRig(7, 7, untilEvent + kKillTailSeconds, "air_kill");
	CHECK(ShotLine(airKill, 1393, 47037, kPriorityKill, 47190, kNoCamera, true) ==
	      "{\"type\":\"shot\",\"tick\":1393,\"broadcast_tick\":47037,\"kind\":\"rig\",\"target\":7,\"target2\":0,"
	      "\"camera\":-1,\"rig\":7,\"position\":[0,0,0],\"angles\":[0,0],\"fov\":90,\"duration\":4.79,"
	      "\"reason\":\"air_kill\",\"score\":100.0,\"event_tick\":47190,\"extend\":true}");

	Shot roundStart;
	roundStart.SetFixed({-560.25f, -513.9f, 1024.0f}, {32.6f, 42.1f, 0.0f}, 90.0f, 0, 7.665f, "round_start");
	CHECK(ShotLine(roundStart, 1393, 47258, kPriorityRoundStart, 47302, 4, false) ==
	      "{\"type\":\"shot\",\"tick\":1393,\"broadcast_tick\":47258,\"kind\":\"fixed\",\"target\":0,\"target2\":0,"
	      "\"camera\":4,\"rig\":-1,\"position\":[-560,-513,1024],\"angles\":[32,42],\"fov\":90,\"duration\":7.66,"
	      "\"reason\":\"round_start\",\"score\":90.0,\"event_tick\":47302,\"extend\":false}");

	Shot action;
	action.SetRig(2, 2, 4.0f, "action");
	CHECK(ShotLine(action, 1393, 47785, 81.19f, 0, kNoCamera, false) ==
	      "{\"type\":\"shot\",\"tick\":1393,\"broadcast_tick\":47785,\"kind\":\"rig\",\"target\":2,\"target2\":0,"
	      "\"camera\":-1,\"rig\":2,\"position\":[0,0,0],\"angles\":[0,0],\"fov\":90,\"duration\":4.00,"
	      "\"reason\":\"action\",\"score\":81.1,\"event_tick\":0,\"extend\":false}");

	RigSample follow;
	follow.tick = 47257;
	follow.origin = {-234.9f, 500.2f, 875.0f};
	follow.look = {-0.4f, -219.0f, 836.7f};
	follow.usable = true;
	CHECK(RigLine(47257, 9, follow) ==
	      "{\"type\":\"rig\",\"tick\":47257,\"rig\":9,\"origin\":[-234,500,875],\"look\":[-0,-219,836],"
	      "\"usable\":true,\"jumped\":false,\"cause\":0}");

	Rigs rigs;
	RigState &wide = rigs.State(kRigWide);
	wide.running = true;
	wide.origin = {-760.5f, -455.0f, 1013.9f};
	wide.look = {-169.0f, 32.0f, 571.0f};
	wide.usable = true;
	wide.jumped = true;
	wide.jumpCause = RigJump::Blocked;
	rigs.Record(kRigWide, 47437);
	std::vector<std::string> lines = RigLines(rigs, 47437);
	REQUIRE(lines.size() == 1);
	CHECK(lines[0] ==
	      "{\"type\":\"rig\",\"tick\":47437,\"rig\":0,\"origin\":[-760,-455,1013],\"look\":[-169,32,571],"
	      "\"usable\":true,\"jumped\":true,\"cause\":3}");
	CHECK(RigLines(rigs, 47438).empty());
}

TEST(TheRealTimelineLoadsIntoTheStores) {
	std::string path = DemoDirectory() + kTimeline;
	if (!std::ifstream(path)) {
		SKIP("the recorded cp_process_f12 timeline is missing");
	}

	MapInfo map;
	map.name = "cp_process_f12";
	for (int index = 0; index < 5; index++) {
		ControlPoint point;
		point.index = index;
		map.points.push_back(point);
	}
	Director director(map, CausalSettings());
	director.SetTickInterval(0.03f);
	ReplayInfo info;
	REQUIRE(director.LoadTimeline(path, info));

	CHECK(info.firstTick == 46969);
	CHECK(info.lastTick == 130658);
	CHECK(info.map == "cp_process_f12");
	CHECK(info.delay == 0.0f);
	CHECK(info.facts == 3020);
	CHECK(info.samples == 30242);
	CHECK(info.objectives == 2537);
	CHECK(director.TickInterval() == 0.015f);
	CHECK(director.GetTimeline().Length() == 3020);
	CHECK(director.GetObjective().SampleCount() == 2537);

	PlayerSample sample;
	REQUIRE(director.GetSnapshots().GetAt(5, 47001, sample));
	CHECK(sample.tick == 46969);
	CHECK(sample.origin == (Vec3{691, -90, 1086}));
	CHECK(sample.health == 185);
	CHECK(sample.team == kTeamRed);
	CHECK(sample.playerClass == kClassSoldier);
	CHECK(sample.alive);
	CHECK(!sample.onGround);
	CHECK(sample.angles[0] == 34.9f);
	CHECK(sample.angles[1] == 83.4f);

	ControlPointState point;
	REQUIRE(director.GetObjective().PointAt(0, 46969, point));
	CHECK(point.owner == kTeamBlue);
	REQUIRE(director.GetObjective().PointAt(3, 46969, point));
	CHECK(point.owner == kTeamRed);
	CHECK(director.GetObjective().ContestedPointAt(46969) == 2);

	// Facts and objective samples hold only integers, so their lines come
	// back byte for byte, but for the kills' "crit", which the plugin does
	// not read.
	std::ifstream file(path);
	std::string line;
	int factIndex = 0, factMismatches = 0;
	int objectiveTick = 0, objectiveMismatches = 0;
	while (std::getline(file, line)) {
		if (line.find("\"type\":\"fact\"") != std::string::npos) {
			size_t crit = line.find(",\"crit\":");
			if (crit != std::string::npos) {
				line.erase(crit, line.size() - 1 - crit);
			}
			factMismatches += FactLine(director.GetTimeline().Get(factIndex++)) == line ? 0 : 1;
		} else if (line.find("\"type\":\"objective\"") != std::string::npos) {
			ObjectiveSample objective;
			size_t at = line.find("\"tick\":") + 7;
			objectiveTick = std::stoi(line.substr(at));
			REQUIRE(director.GetObjective().GetAt(objectiveTick, objective));
			objectiveMismatches += ObjectiveLine(objective) == line ? 0 : 1;
		}
	}
	CHECK(factIndex == 3020);
	CHECK(factMismatches == 0);
	CHECK(objectiveMismatches == 0);
}

TEST(DirectorDescribesAndStartsShots) {
	MapInfo map;
	Director director(map, CausalSettings());
	CHECK(!director.Current().has);
	CHECK(director.Current().camera == kNoCamera);
	CHECK(director.Current().shot.rig == -1);

	PolicyInput input = director.DescribeCurrentShot(1000);
	CHECK(input.leadTicks == 134);
	CHECK(input.minShotTicks == 267);
	CHECK(input.maxShotTicks == 667);
	CHECK(input.windowTicks == 667);
	CHECK(input.captureRadius == 700.0f);
	CHECK(input.capturePushPlayers == 4);
	CHECK(!input.hasCurrent);

	Candidate candidate;
	candidate.SetRig(3, 3, 4.0f, 55.0f, 0, "action");
	Shot shot;
	shot.SetRig(3, 3, 4.0f, "action");
	director.StartShot(shot, candidate, 1000, false);
	director.StartShot(shot, candidate, 1100, true);
	CHECK(director.Current().startTick == 1000);
	CHECK(director.Current().endTick == 1100 + 267);
	input = director.DescribeCurrentShot(1200);
	CHECK(input.hasCurrent);
	CHECK(input.currentRig == 3);
	CHECK(input.currentKind == ShotKind::Rig);
	CHECK(input.currentCamera == kNoCamera);
	CHECK(input.currentScore == 55.0f);

	director.ResetStores();
	CHECK(!director.Current().has);
}

TEST(APluginWrittenTickIntervalKeepsTheDirectorsOwn) {
	MapInfo map;
	ReplayInfo info;
	// The plugin writes 0.015 as its %.6f truncation, 0.014999.
	Director live(map, CausalSettings());
	REQUIRE(live.LoadTimeline(WriteLog("director-ti-live.jsonl", {RecordingWith("0.014999")}), info));
	CHECK(info.tickInterval == std::strtof("0.014999", nullptr));
	CHECK(live.TickInterval() == 0.015f);
	CHECK(live.SecondsToTicks(kRigDeathGraceSeconds) == 100);

	// Another server's tick interval is taken, also when written truncated.
	Director other(map, CausalSettings());
	REQUIRE(other.LoadTimeline(WriteLog("director-ti-other.jsonl", {RecordingWith("0.030000")}), info));
	CHECK(other.TickInterval() == 0.03f);
	other.SetTickInterval(0.03f);
	REQUIRE(other.LoadTimeline(WriteLog("director-ti-again.jsonl", {RecordingWith("0.015000")}), info));
	CHECK(other.TickInterval() == 0.015f);
}

TEST(MalformedLinesAreSkippedOrKeptInRange) {
	Timeline timeline;
	Snapshots snapshots;
	MapInfo map;
	Objective objective(map);
	ReplayInfo info;
	ReplayStores stores{timeline, snapshots, objective};
	const std::string sample = "{\"type\":\"sample\",\"tick\":100,\"client\":1,\"origin\":[0,0,0],\"team\":2,"
	                           "\"alive\":true,\"angles\":[0,0]}";
	LoadReplayLine(sample, info, stores);
	LoadReplayLine("[1,2,3]", info, stores);
	LoadReplayLine("{\"type\":\"sample\",\"tick\":", info, stores);
	LoadReplayLine("{\"type\":\"fact\",\"tick\":-5,\"kind\":\"kill\"}", info, stores);
	LoadReplayLine("{\"type\":\"fact\",\"tick\":2147483648,\"kind\":\"kill\"}", info, stores);
	LoadReplayLine("{\"type\":\"fact\",\"tick\":1e300,\"kind\":\"kill\"}", info, stores);
	CHECK(info.skippedLines == 3);
	CHECK(info.firstTick == 100);
	CHECK(info.lastTick == 100);
	CHECK(timeline.Length() == 0);

	LoadReplayLine("{\"type\":\"recording\",\"tick\":90,\"delay\":1e39,\"tick_interval\":1e39}", info, stores);
	LoadReplayLine("{\"type\":\"recording\",\"tick\":90,\"delay\":500,\"tick_interval\":0.000000000001}", info, stores);
	CHECK(info.tickInterval == 0.0f);
	CHECK(info.delay == 0.0f);  // 1e39 reads as 0, 500 is out of range
	CHECK(info.ignoredValues == 3);

	// A yaw beyond every turn wraps; one beyond the float range reads as 0.
	LoadReplayLine("{\"type\":\"sample\",\"tick\":200,\"client\":1,\"origin\":[0,0,0],\"team\":2,\"alive\":true,"
	               "\"angles\":[0,1e20]}",
	               info, stores);
	LoadReplayLine("{\"type\":\"sample\",\"tick\":300,\"client\":1,\"origin\":[1e39,0,0],\"team\":2,\"alive\":true,"
	               "\"angles\":[0,1e39]}",
	               info, stores);
	PlayerSample read;
	REQUIRE(snapshots.GetInterpolated(1, 150, read));
	CHECK(std::isfinite(read.angles[1]));
	REQUIRE(snapshots.GetAt(1, 300, read));
	CHECK(read.angles[1] == 0.0f);
	CHECK(read.origin.x == 0.0f);

	// Points and teams out of range are mapped to none.
	LoadReplayLine("{\"type\":\"objective\",\"tick\":120,\"contested\":-2,\"frontline\":9,\"round_active\":true,"
	               "\"owners\":[2,3,7,0,0,0,0,0],\"capping\":[-1,0,0,0,0,0,0,0]}",
	               info, stores);
	ObjectiveSample objectiveSample;
	REQUIRE(objective.GetAt(120, objectiveSample));
	CHECK(objectiveSample.contestedPoint == kNoPoint);
	CHECK(objectiveSample.frontlinePoint == kNoPoint);
	CHECK(objectiveSample.owners[1] == kTeamBlue);
	CHECK(objectiveSample.owners[2] == 0);
	CHECK(objectiveSample.cappingTeams[0] == 0);
	CHECK(info.ignoredValues == 3 + 4);
	CHECK(info.objectives == 1);

	// A sample's origin beyond the world's coordinates is dropped to 0,0,0,
	// its team and class out of range are mapped to none.
	LoadReplayLine("{\"type\":\"sample\",\"tick\":400,\"client\":2,\"origin\":[1e30,5,6],\"team\":9,\"class\":12,"
	               "\"alive\":true}",
	               info, stores);
	LoadReplayLine("{\"type\":\"sample\",\"tick\":400,\"client\":3,\"origin\":[65536,-65536,7],\"team\":-1,"
	               "\"class\":9,\"alive\":true}",
	               info, stores);
	REQUIRE(snapshots.GetAt(2, 400, read));
	CHECK(read.origin == (Vec3{0.0f, 0.0f, 0.0f}));
	CHECK(read.team == kTeamUnassigned);
	CHECK(read.playerClass == kClassUnknown);
	REQUIRE(snapshots.GetAt(3, 400, read));
	CHECK(read.origin == (Vec3{kMaxLogCoordinate, -kMaxLogCoordinate, 7.0f}));
	CHECK(read.team == kTeamUnassigned);
	CHECK(read.playerClass == kClassEngineer);
	CHECK(info.ignoredValues == 3 + 4 + 3 + 1);
}

TEST(AWriterOnAFullDiskFailsAndTheReplayCannotWrite) {
	if (!std::ifstream("/dev/full")) {
		SKIP("/dev/full does not exist");
	}
	TimelineLogWriter writer;
	REQUIRE(writer.OpenAt("/dev/full"));
	writer.WriteLine("{\"type\":\"fact\"}");
	writer.Close();
	CHECK(writer.Failed());

	MapInfo map;
	Director director(map, CausalSettings());
	std::string sample = "{\"type\":\"sample\",\"client\":1,\"origin\":[0,0,0],\"team\":2,\"alive\":true,\"tick\":";
	std::string path = WriteLog("director-full-disk.jsonl", {RecordingWith("0.015000"), sample + "100}",
	                                                         sample + "400}"});
	ReplayRun run;
	CHECK(RunReplay(director, path, "/dev/full", 0, OpenWorld(), run) == ReplayResult::CannotWrite);
	CHECK(run.info.samples == 2);

	// The next log opened starts without the failure.
	const char *directory = std::getenv("TMPDIR");
	std::string outputPath = std::string(directory != nullptr ? directory : "/tmp") + "/director-full-disk.out.jsonl";
	CHECK(RunReplay(director, path, outputPath, 0, OpenWorld(), run) == ReplayResult::Done);
	CHECK(!director.Log().Failed());
	std::remove(outputPath.c_str());
}

TEST(TheTickIntervalMustBePositive) {
	MapInfo map;
	Director director(map, CausalSettings());
	for (float wrong : {0.0f, -0.015f, std::numeric_limits<float>::infinity(), std::nanf("")}) {
		bool threw = false;
		try {
			director.SetTickInterval(wrong);
		} catch (const std::invalid_argument &) {
			threw = true;
		}
		CHECK(threw);
	}
	CHECK(director.TickInterval() == kDefaultTickInterval);

	bool threw = false;
	try {
		director.DirectReplay(0, kMaxLogTick + 1, OpenWorld());
	} catch (const std::invalid_argument &) {
		threw = true;
	}
	CHECK(threw);
}

TEST(ALogSpanningMoreThanADayIsNotReplayed) {
	MapInfo map;
	Director director(map, CausalSettings());
	ReplayInfo info;
	info.firstTick = 1000;
	info.lastTick = 1000 + director.SecondsToTicks(kMaxReplaySeconds);
	CHECK(IsReplayableSpan(info, director.TickInterval()));
	info.lastTick++;
	CHECK(!IsReplayableSpan(info, director.TickInterval()));

	std::string sample = "{\"type\":\"sample\",\"client\":1,\"origin\":[0,0,0],\"team\":2,\"alive\":true,\"tick\":";
	std::string path = WriteLog("director-too-long.jsonl",
	                            {RecordingWith("0.015000"), sample + "100}", sample + std::to_string(kMaxLogTick) + "}"});
	const char *directory = std::getenv("TMPDIR");
	std::string outputPath = std::string(directory != nullptr ? directory : "/tmp") + "/director-too-long.out.jsonl";
	std::remove(outputPath.c_str());
	ReplayRun run;
	CHECK(RunReplay(director, path, outputPath, 0, OpenWorld(), run) == ReplayResult::TooLong);
	CHECK(run.info.lastTick == kMaxLogTick);
	CHECK(!std::ifstream(outputPath));
	CHECK(director.GetSnapshots().Length(1) == 0);
}

TEST(ALogStartingAtTickZeroSpansFromIt) {
	MapInfo map;
	Director director(map, CausalSettings());
	std::string sample = "{\"type\":\"sample\",\"client\":1,\"origin\":[0,0,0],\"team\":2,\"alive\":true,\"tick\":";
	std::string path = WriteLog("director-tick-zero.jsonl", {RecordingWith("0.015000"), sample + "0}",
	                                                         sample + std::to_string(kMaxLogTick) + "}"});
	const char *directory = std::getenv("TMPDIR");
	std::string outputPath = std::string(directory != nullptr ? directory : "/tmp") + "/director-tick-zero.out.jsonl";
	std::remove(outputPath.c_str());
	ReplayRun run;
	CHECK(RunReplay(director, path, outputPath, 0, OpenWorld(), run) == ReplayResult::TooLong);
	CHECK(run.info.hasTicks);
	CHECK(run.info.firstTick == 0);
	CHECK(run.info.lastTick == kMaxLogTick);

	ReplayInfo empty;
	ReplayStores stores{director.GetTimeline(), director.GetSnapshots(), director.GetObjective()};
	LoadReplayLine("{\"type\":\"recording\",\"map\":\"cp_x\"}", empty, stores);
	CHECK(!empty.hasTicks);
	CHECK(empty.firstTick == 0 && empty.lastTick == 0);
}
