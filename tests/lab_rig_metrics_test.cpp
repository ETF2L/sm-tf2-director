// Copyright 2026 ETF2L Contributors, Dave
//
// The lab's rig metrics on made up rig lines: constant speed at any sampling
// interval, a turn, a jump, and traces in a world with one solid box.
#include <algorithm>
#include <cmath>
#include <vector>

#include "lab/rig_metrics.h"
#include "test.h"

namespace {

constexpr double kInterval = 0.015;
constexpr int kRig = 5;

lab::RigEntry RigRow(int tick, std::array<double, 3> origin, std::array<double, 3> look) {
	lab::RigEntry row;
	row.tick = tick;
	row.rig = kRig;
	row.origin = origin;
	row.look = look;
	row.usable = true;
	return row;
}

lab::ShotEntry RigShot(int broadcastTick, double seconds, int target = 0) {
	lab::ShotEntry shot;
	shot.broadcastTick = broadcastTick;
	shot.kind = "rig";
	shot.rig = kRig;
	shot.target = target;
	shot.duration = seconds;
	shot.reason = "action";
	return shot;
}

// The camera moving along x at speed units per second, looking 100 units
// ahead, sampled every step ticks from tick 0 to 1000.
lab::RigMetricsInput StraightRun(double speed, int step) {
	lab::RigMetricsInput input;
	input.interval = kInterval;
	for (int tick = 0; tick <= 1000; tick += step) {
		double x = speed * tick * kInterval;
		input.rigs[kRig].push_back(RigRow(tick, {x, 0.0, 0.0}, {x + 100.0, 0.0, 0.0}));
	}
	input.shots = {RigShot(200, 400 * kInterval)};
	return input;
}

// A world with one solid box, traced with the slab method.
class BoxWorld : public director::World {
public:
	BoxWorld(director::Vec3 mins, director::Vec3 maxs) : mins_(mins), maxs_(maxs) {}

	director::Trace TraceRay(director::Vec3 start, director::Vec3 end, director::Mask mask) const override {
		return TraceHull(start, end, {}, {}, mask);
	}

	director::Trace TraceHull(director::Vec3 start, director::Vec3 end, director::Vec3 mins, director::Vec3 maxs,
	                          director::Mask) const override {
		director::Trace trace;
		trace.end = end;
		float enter = 0.0f, leave = 1.0f;
		for (int axis = 0; axis < 3; axis++) {
			float low = mins_[axis] - maxs[axis], high = maxs_[axis] - mins[axis];
			float delta = end[axis] - start[axis];
			if (delta == 0.0f) {
				if (start[axis] < low || start[axis] > high) {
					return trace;
				}
				continue;
			}
			float first = (low - start[axis]) / delta, second = (high - start[axis]) / delta;
			enter = std::max(enter, std::min(first, second));
			leave = std::min(leave, std::max(first, second));
		}
		if (enter > leave) {
			return trace;
		}
		trace.hit = true;
		trace.fraction = enter;
		trace.end = start + (end - start) * enter;
		return trace;
	}

	bool PointOutsideWorld(director::Vec3) const override { return false; }

private:
	director::Vec3 mins_, maxs_;
};

}  // namespace

TEST(LabRigMetricsMeasureConstantSpeedAtAnySampling) {
	for (int step : {4, 33}) {
		lab::RigMetrics metrics = lab::ComputeRigMetrics(StraightRun(300.0, step), {});
		CHECK_NEAR(metrics.airSeconds, 6.0, 1e-9);
		CHECK_NEAR(metrics.onAir.seconds, 6.0, 1e-9);
		CHECK_NEAR(metrics.onAir.speed.median, 300.0, 1e-6);
		CHECK_NEAR(metrics.onAir.speed.p95, 300.0, 1e-6);
		CHECK_NEAR(metrics.all.speed.max, 300.0, 1e-6);
		CHECK_NEAR(metrics.all.lookSpeed.max, 300.0, 1e-6);
		CHECK_NEAR(metrics.all.turnRate.max, 0.0, 1e-9);
		CHECK_NEAR(metrics.all.acceleration.max, 0.0, 1e-6);
		CHECK(metrics.all.overEither.count == 0);
		CHECK(!metrics.traced);
	}
}

TEST(LabRigMetricsCountTimeOverTheSpeedLimit) {
	lab::RigMetrics metrics = lab::ComputeRigMetrics(StraightRun(900.0, 10), {});
	CHECK(metrics.onAir.overSpeed.count == 1);
	CHECK_NEAR(metrics.onAir.overSpeed.seconds, 6.0, 1e-9);
	CHECK(metrics.onAir.overTurn.count == 0);
	CHECK_NEAR(metrics.all.overSpeed.seconds, 1000 * kInterval, 1e-9);
}

TEST(LabRigMetricsMeasureTheTurnRate) {
	// A still camera whose view turns at 180 degrees per second up to tick
	// 64, then stays.
	lab::RigMetricsInput input;
	input.interval = kInterval;
	for (int tick = 0; tick <= 200; tick += 4) {
		double degrees = std::min(tick, 64) * kInterval * 180.0;
		double radians = degrees * 3.14159265358979323846 / 180.0;
		input.rigs[kRig].push_back(
		    RigRow(tick, {0.0, 0.0, 0.0}, {100.0 * std::cos(radians), 100.0 * std::sin(radians), 0.0}));
	}
	input.shots = {RigShot(0, 200 * kInterval)};
	lab::RigMetrics metrics = lab::ComputeRigMetrics(input, {});
	CHECK_NEAR(metrics.onAir.turnRate.max, 180.0, 1e-3);
	CHECK(metrics.onAir.overTurn.count == 1);
	CHECK_NEAR(metrics.onAir.overTurn.seconds, 64 * kInterval, 1e-9);
	CHECK_NEAR(metrics.onAir.speed.max, 0.0, 1e-9);
}

TEST(LabRigMetricsCountJumpsOnAirAndLeaveThemOutOfTheMotion) {
	lab::RigMetricsInput input = StraightRun(300.0, 33);
	std::vector<lab::RigEntry> &rows = input.rigs[kRig];
	// At tick 396, on air, the camera jumps 5000 units because its view was blocked.
	for (lab::RigEntry &row : rows) {
		row.origin[1] = row.tick >= 396 ? 5000.0 : 0.0;
		row.look[1] = row.origin[1];
	}
	auto jump = std::find_if(rows.begin(), rows.end(), [](const lab::RigEntry &row) { return row.tick == 396; });
	REQUIRE(jump != rows.end());
	jump->jumped = true;
	jump->cause = 3;
	rows.front().jumped = true;  // the start, off air
	rows.front().cause = 1;
	lab::RigMetrics metrics = lab::ComputeRigMetrics(input, {});
	CHECK(metrics.onAir.jumps == 1);
	CHECK(metrics.onAir.jumpsByCause[3] == 1);
	CHECK(metrics.all.jumps == 2);
	CHECK(metrics.all.jumpsByCause[1] == 1);
	CHECK_NEAR(metrics.all.speed.max, 300.0, 1e-6);
	CHECK_NEAR(metrics.onAir.seconds, 6.0 - 33 * kInterval, 1e-9);
	const std::vector<lab::RigSampleDetail> &details = metrics.details.at(kRig);
	CHECK(std::isnan(details[static_cast<size_t>(jump - rows.begin())].speed));
}

TEST(LabRigMetricsTraceSolidPathsAndHiddenSubjects) {
	// A box from x 100 to 200; the camera passes through it at y 0, its
	// subject (client 7) stands behind the box's far side.
	BoxWorld world({100.0f, -50.0f, -50.0f}, {200.0f, 50.0f, 50.0f});
	lab::RigMetricsInput input;
	input.interval = kInterval;
	input.rigs[kRig] = {RigRow(0, {0.0, 0.0, 0.0}, {10.0, 0.0, 0.0}), RigRow(10, {150.0, 0.0, 0.0}, {160.0, 0.0, 0.0}),
	                    RigRow(20, {300.0, 0.0, 0.0}, {310.0, 0.0, 0.0}),
	                    RigRow(30, {300.0, 200.0, 0.0}, {310.0, 200.0, 0.0})};
	input.shots = {RigShot(0, 40 * kInterval, 7)};
	input.subjects[7] = {{0, {600.0, 0.0, -68.0}, true}, {40, {600.0, 0.0, -68.0}, true}};
	lab::RigMetricsOptions options;
	options.world = &world;
	lab::RigMetrics metrics = lab::ComputeRigMetrics(input, options);
	const std::vector<lab::RigSampleDetail> &details = metrics.details.at(kRig);
	REQUIRE(details.size() == 4);
	CHECK(!details[0].inSolid);
	CHECK(details[0].subjectHidden);  // the box lies between
	CHECK(details[1].inSolid);
	CHECK(details[1].pathBlocked);
	CHECK(details[2].pathBlocked);  // from inside the box
	CHECK(!details[2].inSolid);
	CHECK(!details[2].subjectHidden);
	CHECK(!details[3].pathBlocked);
	CHECK(!details[3].subjectHidden);
	CHECK_NEAR(metrics.inSolidSeconds, 10 * kInterval, 1e-9);
	CHECK_NEAR(metrics.pathBlockedSeconds, 20 * kInterval, 1e-9);
	CHECK_NEAR(metrics.solidOrBlockedSeconds, 20 * kInterval, 1e-9);
	// Each sample holds until the next; the last one as long as the segment before it.
	CHECK_NEAR(metrics.subjectCheckedSeconds, 40 * kInterval, 1e-9);
	CHECK_NEAR(metrics.subjectHiddenSeconds, 20 * kInterval, 1e-9);
	CHECK(metrics.traces == 4 + 3 + 4);
}
