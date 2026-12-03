// Copyright 2026 ETF2L Contributors, Dave
//
// The rig programs stepped over the first minute of a real recorded
// timeline, as the plugin's replay steps them: in an open world, and on the
// real map when its BSP file is there.
#include <fstream>
#include <string>
#include <vector>

#include "causal_settings.h"
#include "director/director.h"
#include "director/rig_programs.h"
#include "director/world.h"
#include "test.h"
#include "test_data.h"

#if __has_include("director/bsp/map.h")
#include "director/bsp/map.h"
#include "lab/replay.h"
#define RIG_TESTS_HAVE_BSP 1
#endif

using namespace director;

namespace {

std::string TimelinePath() { return test::DemosDirectory() + "demostf/1531289-cp_process_f12.timeline.jsonl"; }

constexpr float kStepSeconds = 60.0f;
// Furthest a follow camera stands from its player's eyes in the open: the
// air distance back, the shoulder and the height.
constexpr float kFollowFarthest = 200.0f;

// Steps the rigs from the timeline's first tick over kStepSeconds, as
// StepReplayRigs does; returns the ticks the rigs took samples at.
std::vector<int> StepFirstMinute(Director &director, const ReplayInfo &info, const World &world) {
	float dt = static_cast<float>(kReplayRigStepTicks) * director.TickInterval();
	int lastTick = info.firstTick + director.SecondsToTicks(kStepSeconds);
	std::vector<int> sampleTicks;
	for (int tick = info.firstTick; tick <= lastTick && tick <= info.lastTick; tick += kReplayRigStepTicks) {
		if (director.StepRigs(tick, dt, world)) {
			sampleTicks.push_back(tick);
		}
	}
	return sampleTicks;
}

void CheckSampleCadence(const Director &director, const std::vector<int> &sampleTicks) {
	REQUIRE(sampleTicks.size() > 100);
	// A sample is due RIG_SAMPLE_SECONDS after the last, at the next step.
	int dueTicks = SecondsToRigTicks(kRigSampleSeconds, director.TickInterval());
	int cadence = (dueTicks + kReplayRigStepTicks - 1) / kReplayRigStepTicks * kReplayRigStepTicks;
	int offCadence = 0;
	for (size_t index = 1; index < sampleTicks.size(); index++) {
		offCadence += sampleTicks[index] - sampleTicks[index - 1] == cadence ? 0 : 1;
	}
	CHECK(offCadence == 0);
}

// Every sample of a follow rig whose player is alive there stands within
// farthest of the player's eyes. Returns how many samples were checked.
int CheckFollowRigsStayNear(const Director &director, const std::vector<int> &sampleTicks, float farthest) {
	int checked = 0;
	for (int client = 1; client <= kMaxPlayers; client++) {
		for (int tick : sampleTicks) {
			RigSample sample;
			if (!director.GetRigs().GetAt(client, tick, sample) || sample.tick != tick) {
				continue;
			}
			RigSubject subject = ReadRecordedSubject(director.GetSnapshots(), client, tick);
			if (!subject.present || !subject.alive) {
				continue;
			}
			CHECK(Distance(sample.origin, subject.eye) <= farthest);
			checked++;
		}
	}
	return checked;
}

MapInfo ProcessWithoutGeometry() {
	MapInfo map;
	map.name = "cp_process_f12";
	for (int index = 0; index < 5; index++) {
		ControlPoint point;
		point.index = index;
		point.position = {0.0f, -1500.0f + 750.0f * static_cast<float>(index), 500.0f};
		map.points.push_back(point);
	}
	return map;
}

}  // namespace

TEST(RigsStepOverTheFirstMinuteInTheOpen) {
	std::string path = TimelinePath();
	if (!std::ifstream(path)) {
		SKIP("the recorded cp_process_f12 timeline is missing");
	}

	Director director(ProcessWithoutGeometry(), CausalSettings());
	ReplayInfo info;
	REQUIRE(director.LoadTimeline(path, info));
	OpenWorld world;
	std::vector<int> sampleTicks = StepFirstMinute(director, info, world);

	CheckSampleCadence(director, sampleTicks);
	CHECK(sampleTicks.front() == info.firstTick);
	const Rigs &rigs = director.GetRigs();
	CHECK(rigs.SampleCount(kRigWide) == static_cast<int>(sampleTicks.size()));
	CHECK(rigs.SampleCount(kRigPoint) == static_cast<int>(sampleTicks.size()));

	// The first sample of every rig is its start.
	RigSample first;
	REQUIRE(rigs.GetAt(kRigPoint, info.firstTick, first));
	CHECK(first.jumped);
	CHECK(first.jumpCause == RigJump::Start);
	CHECK(first.point >= 0 && first.point < 5);
	REQUIRE(rigs.GetAt(kRigWide, info.firstTick, first));
	CHECK(first.jumped);

	// Nothing blocks a view in the open: every follow rig is usable and near.
	int followRigs = 0;
	for (int client = 1; client <= kMaxPlayers; client++) {
		followRigs += rigs.SampleCount(client) > 0 ? 1 : 0;
	}
	CHECK(followRigs >= 12);
	CHECK(CheckFollowRigsStayNear(director, sampleTicks, kFollowFarthest) > 1000);
}

#ifdef RIG_TESTS_HAVE_BSP
TEST(RigsStepOverTheFirstMinuteOnTheRealMap) {
	std::string path = TimelinePath();
	if (!std::ifstream(path)) {
		SKIP("the recorded cp_process_f12 timeline is missing");
	}
	bsp::Result<std::string> mapPath =
	    bsp::FindMapFile("cp_process_f12", lab::MapDirectories(lab::DefaultGameDirectory()));
	if (!mapPath) {
		SKIP("cp_process_f12.bsp is missing");
	}

	bsp::Result<bsp::Map> map = bsp::Map::Load(*mapPath.value);
	REQUIRE(map);
	Director director(map.value->Info(), CausalSettings());
	ReplayInfo info;
	REQUIRE(director.LoadTimeline(path, info));
	const World &world = map.value->GetWorld();
	std::vector<int> sampleTicks = StepFirstMinute(director, info, world);

	CheckSampleCadence(director, sampleTicks);
	const Rigs &rigs = director.GetRigs();
	CHECK(rigs.SampleCount(kRigWide) > 0);
	CHECK(rigs.SampleCount(kRigPoint) > 0);

	// Walls only pull the follow cameras in.
	CHECK(CheckFollowRigsStayNear(director, sampleTicks, kFollowFarthest) > 1000);

	// The rigs see their subjects most of the time.
	int usable = 0, total = 0;
	for (int rig : {kRigWide, kRigPoint}) {
		for (int tick : sampleTicks) {
			RigSample sample;
			if (rigs.GetAt(rig, tick, sample) && sample.tick == tick) {
				usable += sample.usable ? 1 : 0;
				total++;
			}
		}
	}
	CHECK(total > 0 && usable * 2 > total);
}
#endif
