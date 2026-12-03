// Copyright 2026 ETF2L Contributors, Dave
//
// The rigs' geometry and smoothing (rig_math.inc).
#include "director/rig_math.h"
#include "director/rigs.h"
#include "director/world.h"
#include "test.h"

using namespace director;

namespace {

// A world with one wall: the plane x = wallX stops every trace that crosses it.
class WallWorld : public World {
public:
	explicit WallWorld(float wallX) : wallX_(wallX) {}

	Trace TraceRay(Vec3 start, Vec3 end, Mask) const override { return Sweep(start, end, 0.0f); }
	Trace TraceHull(Vec3 start, Vec3 end, Vec3, Vec3 maxs, Mask) const override { return Sweep(start, end, maxs.x); }
	bool PointOutsideWorld(Vec3) const override { return false; }

private:
	Trace Sweep(Vec3 start, Vec3 end, float hull) const {
		Trace trace;
		trace.end = end;
		float stopX = wallX_ - hull;
		if (end.x <= stopX || start.x >= end.x) {
			return trace;
		}
		trace.hit = true;
		trace.fraction = (stopX - start.x) / (end.x - start.x);
		trace.end = start + (end - start) * trace.fraction;
		trace.normal = {-1.0f, 0.0f, 0.0f};
		return trace;
	}

	float wallX_;
};

}  // namespace

TEST(RigSpringSettlesOnItsTarget) {
	float value = 0.0f, rate = 0.0f;
	RigSpring(value, rate, 10.0f, 2.0f, 0.06f);
	CHECK(value > 0.0f && value < 10.0f);
	CHECK(rate > 0.0f);
	for (int step = 0; step < 500; step++) {
		RigSpring(value, rate, 10.0f, 2.0f, 0.06f);
	}
	CHECK_NEAR(value, 10.0, 1e-3);
	CHECK_NEAR(rate, 0.0, 1e-3);

	// A step of zero changes nothing; a huge one stays stable.
	float still = 3.0f, stillRate = 1.0f;
	RigSpring(still, stillRate, 10.0f, 2.0f, 0.0f);
	CHECK(still == 3.0f && stillRate == 1.0f);
	float big = 0.0f, bigRate = 0.0f;
	RigSpring(big, bigRate, 10.0f, 2.0f, 1000.0f);
	CHECK(big > 9.9f && big <= 10.0f);
}

TEST(RigAngleDifferenceWraps) {
	CHECK(RigAngleDifference(10.0f, 350.0f) == 20.0f);
	CHECK(RigAngleDifference(350.0f, 10.0f) == -20.0f);
	CHECK(RigAngleDifference(180.0f, 0.0f) == 180.0f);
	CHECK(RigAngleDifference(-180.0f, 0.0f) == -180.0f);
	CHECK(RigAngleDifference(720.0f + 90.0f, 0.0f) == 90.0f);
}

TEST(RigSpringAngleTurnsTheShortWay) {
	float yaw = 170.0f, rate = 0.0f;
	for (int step = 0; step < 400; step++) {
		RigSpringAngle(yaw, rate, -170.0f, 5.0f, 0.06f);
		CHECK(yaw >= -180.0f && yaw <= 180.0f);
	}
	// From 170 over 180 to -170, never back through 0.
	CHECK_NEAR(yaw, -170.0, 1e-2);
}

TEST(RigOrbitPointLiesOnItsSphere) {
	Vec3 center{100.0f, -50.0f, 20.0f};
	Vec3 ahead = RigOrbitPoint(center, 0.0f, 0.0f, 300.0f);
	CHECK_NEAR(ahead.x, 400.0, 1e-3);
	CHECK_NEAR(ahead.y, -50.0, 1e-3);
	CHECK_NEAR(ahead.z, 20.0, 1e-3);

	Vec3 side = RigOrbitPoint(center, 90.0f, 30.0f, 200.0f);
	CHECK_NEAR(side.x, 100.0, 1e-3);
	CHECK_NEAR(side.y, -50.0 + 200.0 * std::cos(30.0 * 3.14159265358979 / 180.0), 1e-3);
	CHECK_NEAR(side.z, 120.0, 1e-3);
	CHECK_NEAR(Distance(side, center), 200.0, 1e-3);
}

TEST(RigClearPathRunsFreeInAnOpenWorld) {
	OpenWorld world;
	Vec3 clear;
	CHECK(RigClearPath(world, {0, 0, 0}, {500, 20, 30}, clear));
	CHECK(clear == (Vec3{500, 20, 30}));
	CHECK(RigClearPathWithHull(world, {0, 0, 0}, {-90, 0, 0}, kRigHullChoose, clear));
	CHECK(clear == (Vec3{-90, 0, 0}));
}

TEST(RigClearPathStopsAtAWall) {
	WallWorld world(100.0f);
	Vec3 clear;
	CHECK(!RigClearPath(world, {0, 0, 0}, {200, 0, 0}, clear));
	CHECK_NEAR(clear.x, 100.0 - kRigHull, 1e-3);
	CHECK_NEAR(RigShareOfPath({0, 0, 0}, {200, 0, 0}, clear), 0.45, 1e-5);
	CHECK(RigClearPath(world, {0, 0, 0}, {50, 0, 0}, clear));
	CHECK(RigShareOfPath({0, 0, 0}, {0.5f, 0, 0}, {0, 0, 0}) == 1.0f);
}

TEST(RigLerpAndClamp) {
	Vec3 middle = RigLerp({0, 0, 0}, {10, -20, 40}, 0.5f);
	CHECK(middle == (Vec3{5, -10, 20}));
	CHECK(RigClamp(-1.0f, 0.0f, 1.0f) == 0.0f);
	CHECK(RigClamp(2.0f, 0.0f, 1.0f) == 1.0f);
	CHECK(RigClamp(0.25f, 0.0f, 1.0f) == 0.25f);
}
