// Copyright 2026 ETF2L Contributors, Dave
//
// The policy on a real recorded timeline (cp_process_f12): the first two
// minutes directed in an open world, and the whole match on the map's BSP
// with the rig samples of the plugin's own replay, whose shot lines it must
// repeat. Each test skips when its files are missing.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "causal_settings.h"
#include "director/bsp/map.h"
#include "director/director.h"
#include "lab/replay.h"
#include "test.h"
#include "test_data.h"
#include "yyjson.h"

using namespace director;

namespace {

const char *const kTimeline = "1531289-cp_process_f12.timeline.jsonl";


bool Exists(const std::string &path) {
	return static_cast<bool>(std::ifstream(path));
}

// The lines of type shot in the file at path, without the server tick the
// plugin stamps them with.
std::vector<std::string> ShotLines(const std::string &path) {
	std::vector<std::string> shots;
	std::ifstream in(path);
	std::string line;
	while (std::getline(in, line)) {
		if (line.find("\"type\":\"shot\"") == std::string::npos) {
			continue;
		}
		size_t tickStart = line.find("\"tick\":");
		size_t tickEnd = line.find(',', tickStart);
		shots.push_back(line.substr(0, tickStart) + line.substr(tickEnd + 1));
	}
	return shots;
}

Vec3 ReadVector(yyjson_val *array) {
	return {static_cast<float>(yyjson_get_num(yyjson_arr_get(array, 0))),
	        static_cast<float>(yyjson_get_num(yyjson_arr_get(array, 1))),
	        static_cast<float>(yyjson_get_num(yyjson_arr_get(array, 2)))};
}

// Replaces the rig samples with the rig lines of the plugin's replay at path.
// Those lines do not tell which point the point rig frames; that comes from
// the library's own samples (ours).
void LoadPluginRigs(const std::string &path, const Rigs &ours, Rigs &rigs) {
	rigs.Clear();
	std::ifstream in(path);
	std::string line;
	while (std::getline(in, line)) {
		if (line.find("\"type\":\"rig\"") == std::string::npos) {
			continue;
		}
		yyjson_doc *document = yyjson_read(line.c_str(), line.size(), 0);
		yyjson_val *root = yyjson_doc_get_root(document);
		int tick = yyjson_get_int(yyjson_obj_get(root, "tick"));
		int rig = yyjson_get_int(yyjson_obj_get(root, "rig"));
		RigState &state = rigs.State(rig);
		state.running = true;
		state.origin = ReadVector(yyjson_obj_get(root, "origin"));
		state.look = ReadVector(yyjson_obj_get(root, "look"));
		state.usable = yyjson_get_bool(yyjson_obj_get(root, "usable"));
		state.jumped = yyjson_get_bool(yyjson_obj_get(root, "jumped"));
		state.jumpCause = static_cast<RigJump>(yyjson_get_int(yyjson_obj_get(root, "cause")));
		RigSample sample;
		state.point = rig == kRigPoint && ours.GetAt(rig, tick, sample) ? sample.point : kNoPoint;
		rigs.Record(rig, tick);
		yyjson_doc_free(document);
	}
}

void StepRigsOver(Director &director, int firstTick, int lastTick, const World &world) {
	float dt = static_cast<float>(kReplayRigStepTicks) * director.TickInterval();
	for (int tick = firstTick; tick <= lastTick; tick += kReplayRigStepTicks) {
		director.StepRigs(tick, dt, world);
	}
}

}  // namespace

TEST(TheFirstTwoMinutesOfProcessCutPlausibly) {
	std::string path = test::GoldenDirectory() + kTimeline;
	if (!Exists(path)) {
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
	ReplayInfo info;
	REQUIRE(director.LoadTimeline(path, info));

	OpenWorld world;
	int lastTick = info.firstTick + director.SecondsToTicks(120.0f);
	StepRigsOver(director, info.firstTick, lastTick, world);
	int cuts = director.DirectReplay(info.firstTick, lastTick, world);

	std::printf("  %d cuts in the first two minutes\n", cuts);
	CHECK(cuts >= 2 * 2);
	CHECK(cuts <= 20 * 2);
	CHECK(director.Current().has);
	CHECK(director.GetPolicy().HistoryCount() > 0);
}

TEST(ThePolicyRepeatsThePluginsShotsOnProcess) {
	std::string path = test::GoldenDirectory() + kTimeline;
	std::string replayPath = path + ".replay.jsonl";
	bsp::Result<std::string> mapPath =
	    bsp::FindMapFile("cp_process_f12", lab::MapDirectories(lab::DefaultGameDirectory()));
	if (!Exists(path) || !Exists(replayPath) || !mapPath) {
		SKIP("the recorded cp_process_f12 timeline, its replay or the map is missing");
	}
	bsp::Result<bsp::Map> map = bsp::Map::Load(*mapPath.value);
	REQUIRE(map);
	const World &world = map.value->GetWorld();

	Director director(map.value->Info(), CausalSettings());
	ReplayInfo info;
	REQUIRE(director.LoadTimeline(path, info));
	StepRigsOver(director, info.firstTick, info.lastTick, world);
	Rigs ours = director.GetRigs();
	LoadPluginRigs(replayPath, ours, director.GetRigs());

	const char *temporaryDirectory = std::getenv("TMPDIR");
	std::string outputPath =
	    std::string(temporaryDirectory != nullptr ? temporaryDirectory : "/tmp") + "/director-policy-replay-test.jsonl";
	REQUIRE(director.Log().OpenAt(outputPath));
	director.DirectReplay(info.firstTick, info.lastTick, world);
	director.Log().Close();

	std::vector<std::string> expected = ShotLines(replayPath);
	std::vector<std::string> actual = ShotLines(outputPath);
	std::remove(outputPath.c_str());
	CHECK(actual.size() == expected.size());
	size_t equal = 0;
	while (equal < expected.size() && equal < actual.size() && actual[equal] == expected[equal]) {
		equal++;
	}
	if (equal < expected.size() && equal < actual.size()) {
		test::Fail(__FILE__, __LINE__, "shot " + std::to_string(equal) + " differs:\n    plugin " + expected[equal] +
		                                   "\n    ours   " + actual[equal]);
	}
	CHECK(equal == expected.size());
}
