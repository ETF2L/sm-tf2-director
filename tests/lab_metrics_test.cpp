// Copyright 2026 ETF2L Contributors, Dave
//
// The lab's port of shot-metrics.py and the comparison of replay outputs, on
// made up shots. On real logs the port's text is the script's byte for byte,
// checked by diffing both on the golden matches.
#include <string>
#include <vector>

#include "lab/compare.h"
#include "lab/error.h"
#include "lab/metrics.h"
#include "test.h"

namespace {

lab::ShotEntry Shot(int broadcastTick, const char *kind, int target, const char *reason, int rig = -1) {
	lab::ShotEntry shot;
	shot.broadcastTick = broadcastTick;
	shot.kind = kind;
	shot.target = target;
	shot.reason = reason;
	shot.rig = rig;
	shot.duration = 4.0;
	shot.score = 100.0;
	return shot;
}

}  // namespace

TEST(LabMetricsCountBackAndForthAndDeadTime) {
	lab::MetricsInput input;
	input.interval = 0.015;
	// 2 -> 3 -> 2 -> 3 within 10 seconds, the last on a rig while 3 is dead for 3 seconds.
	input.shots = {Shot(0, "first_person", 2, "kill"), Shot(200, "first_person", 3, "action"),
	               Shot(400, "first_person", 2, "kill"), Shot(600, "rig", 3, "medic_death", 3),
	               Shot(800, "fixed", 0, "cap_start")};
	input.samples[3] = {{0, true}, {500, false}};
	input.facts = {{100, "kill", 2, 3, 0, -1, 2}};
	input.shots[0].eventTick = 100;
	lab::Metrics metrics = lab::ComputeMetrics(input);
	CHECK(metrics.cuts == 5);
	CHECK(metrics.backAndForth == 2);
	CHECK(metrics.longestFirstPersonRun == 3);
	CHECK(metrics.shownKills == 1);
	REQUIRE(metrics.deadRuns.size() == 1);  // 3 is alive from 200 to 400, dead from 600 to 800
	CHECK_NEAR(metrics.deadRuns[0].seconds, 3.0, 1e-9);
	CHECK(metrics.kinds.front().name == "first_person/kill");
	CHECK(metrics.kinds.front().count == 2);
	std::string text = lab::FormatMetrics(metrics);
	CHECK(text.compare(0, 29, "cuts 5 over 0.2 min = 25.0/mi") == 0);
	CHECK(text.find("kills framed: 1/1 (100%)\n") != std::string::npos);
}

TEST(LabMetricsWithoutCutsSayNoShots) {
	lab::MetricsInput input;
	CHECK(lab::FormatMetrics(lab::ComputeMetrics(input)) == "no shots\n");
}

TEST(LabCompareAlignsShotsByBroadcastTick) {
	std::vector<lab::ShotEntry> a = {Shot(0, "rig", 2, "action", 2), Shot(100, "first_person", 3, "kill"),
	                                 Shot(200, "fixed", 0, "cap_start")};
	std::vector<lab::ShotEntry> b = a;
	b[1].score = 99.8;      // within 0.5: still identical
	b[2].kind = "rig";      // differs in kind
	b.push_back(Shot(300, "first_person", 4, "kill"));
	lab::ShotComparison comparison = lab::CompareShots(a, b, 0.015);
	CHECK(comparison.shotsA == 3);
	CHECK(comparison.shotsB == 4);
	CHECK(comparison.alignedShots == 3);
	CHECK(comparison.identicalShots == 2);
	CHECK(comparison.sameKindAndTarget == 2);
	REQUIRE(comparison.firstDivergences.size() == 2);
	CHECK(comparison.firstDivergences[0].broadcastTick == 200);
	CHECK(!comparison.firstDivergences[1].a);
	// A: 0 to 467 on air (the last shot runs 4 s); B: 0 to 567; the same up to 200.
	CHECK(comparison.airTicksEither == 567);
	CHECK(comparison.airTicksAgreeing == 200);
}

TEST(LabCompareRefusesShotsOnAirLongerThanAReplay) {
	auto isRefused = [](const std::vector<lab::ShotEntry> &shots) {
		try {
			lab::CompareShots(shots, {}, 0.015);
		} catch (const lab::LabError &error) {
			return std::string(error.what()).find("more than a replay steps through") != std::string::npos;
		}
		return false;
	};
	// A corrupt replay's shots once took one pointer per tick of their span.
	CHECK(isRefused({Shot(0, "rig", 2, "action"), Shot(1000000000, "rig", 2, "action")}));
	lab::ShotEntry endless = Shot(100, "first_person", 3, "kill");
	endless.duration = 1e300;
	CHECK(isRefused({endless}));
	// Four hours of them are compared.
	CHECK(!isRefused({Shot(0, "rig", 2, "action"), Shot(960000, "rig", 2, "action")}));
}

TEST(LabCompareMeasuresRigsAtSharedTicks) {
	lab::RigEntry row;
	row.rig = 5;
	row.usable = true;
	std::vector<lab::RigEntry> a, b;
	for (int tick = 0; tick < 10; tick++) {
		row.tick = tick * 36;
		a.push_back(row);
		row.origin = {tick == 9 ? 40.0 : 0.0, 0.0, 0.0};
		b.push_back(row);
		row.origin = {0.0, 0.0, 0.0};
	}
	std::vector<lab::RigComparison> rigs = lab::CompareRigs(a, b);
	REQUIRE(rigs.size() == 1);
	CHECK(rigs[0].samples == 10);
	CHECK_NEAR(rigs[0].origin.max, 40.0, 1e-9);
	CHECK_NEAR(rigs[0].origin.median, 0.0, 1e-9);
	CHECK(rigs[0].originDivergences == 1);
	CHECK(rigs[0].firstOriginDivergences[0].tick == 324);
	CHECK_NEAR(rigs[0].usableAgreement, 100.0, 1e-9);
}
