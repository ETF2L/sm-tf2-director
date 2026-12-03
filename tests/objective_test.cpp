// Copyright 2026 ETF2L Contributors, Dave
//
// A point's state at a tick, from the map and the objective samples, and the
// map cameras that see it.
#include <stdexcept>

#include "director/cameras.h"
#include "director/candidates.h"
#include "director/objective.h"
#include "test.h"

using namespace director;

namespace {

MapInfo ThreePointMap() {
	MapInfo map;
	map.name = "cp_test";
	for (int index = 0; index < 3; index++) {
		ControlPoint point;
		point.index = index;
		point.position = {static_cast<float>(index) * 1000.0f, 0.0f, 0.0f};
		map.points.push_back(point);
	}
	return map;
}

ObjectiveSample SampleAt(int tick, int contested, int owner0, int owner1, int owner2, int capping1) {
	ObjectiveSample sample;
	sample.tick = tick;
	sample.contestedPoint = contested;
	sample.frontlinePoint = 1;
	sample.roundActive = true;
	sample.owners[0] = owner0;
	sample.owners[1] = owner1;
	sample.owners[2] = owner2;
	sample.cappingTeams[1] = capping1;
	return sample;
}

}  // namespace

TEST(PointStateComesFromTheMapAndTheSampleAtTheTick) {
	Objective objective(ThreePointMap());
	CHECK(objective.PointCount() == 3);

	ControlPointState point;
	REQUIRE(objective.PointAt(1, 50, point));
	CHECK(point.index == 1);
	CHECK(point.position == (Vec3{1000, 0, 0}));
	CHECK(point.owner == 0);
	CHECK(objective.ContestedPointAt(50) == kNoPoint);
	CHECK(!objective.IsRoundActiveAt(50));

	objective.AddSample(SampleAt(100, 1, kTeamRed, 0, kTeamBlue, 0));
	objective.AddSample(SampleAt(133, 1, kTeamRed, 0, kTeamBlue, kTeamRed));
	objective.AddSample(SampleAt(166, 2, kTeamRed, kTeamRed, kTeamBlue, 0));

	REQUIRE(objective.PointAt(1, 132, point));
	CHECK(point.owner == 0);
	CHECK(point.cappingTeam == 0);
	REQUIRE(objective.PointAt(1, 140, point));
	CHECK(point.cappingTeam == kTeamRed);
	CHECK(point.teamInZone == 0);
	CHECK(!point.locked);
	REQUIRE(objective.PointAt(1, 500, point));
	CHECK(point.owner == kTeamRed);
	REQUIRE(objective.PointAt(2, 500, point));
	CHECK(point.owner == kTeamBlue);
	CHECK(!objective.PointAt(3, 500, point));
	CHECK(!objective.PointAt(-1, 500, point));

	CHECK(objective.ContestedPointAt(165) == 1);
	CHECK(objective.ContestedPointAt(166) == 2);
	CHECK(objective.FrontlinePointAt(166) == 1);
	CHECK(objective.IsRoundActiveAt(166));

	objective.Prune(140);
	CHECK(objective.SampleCount() == 2);
	ObjectiveSample sample;
	REQUIRE(objective.GetAt(140, sample));
	CHECK(sample.tick == 133);
}

TEST(CamerasPreferThePointsOwnCamera) {
	MapInfo map = ThreePointMap();
	MapCamera near;
	near.origin = {1000, -300, 64};
	near.angles = {0, 90, 0};  // looks along +y at point 1
	map.cameras.push_back(near);
	MapCamera owned;
	owned.origin = {1000, -1500, 64};
	owned.angles = {0, 90, 0};
	owned.point = 1;
	owned.fov = 0.0f;  // becomes the default
	map.cameras.push_back(owned);
	MapCamera away;
	away.origin = {1000, -200, 64};
	away.angles = {0, -90, 0};  // looks away
	map.cameras.push_back(away);

	Cameras cameras(map);
	OpenWorld world;
	MapCamera camera;
	REQUIRE(cameras.Get(1, camera));
	CHECK(camera.fov == kCameraDefaultFov);
	CHECK(!cameras.Get(3, camera));

	Vec3 target{1000, 0, 64};
	CHECK(IsInViewCone(map.cameras[0], target));
	CHECK(!IsInViewCone(map.cameras[2], target));
	CHECK(cameras.FindWithLineOfSight(world, target, kNoPoint) == 0);
	CHECK(cameras.FindWithLineOfSight(world, target, 1) == 1);

	Objective objective(map);
	ControlPointState point;
	REQUIRE(objective.PointAt(1, 0, point));
	CHECK(FindCameraForPoint(cameras, world, point) == 1);
	// 27 degrees off the view of a 90 degree camera is the cone's edge.
	CHECK(!IsInViewCone(map.cameras[0], {1000 + 300, -300 + 300, 64}));
}

TEST(ObjectiveSamplesAreParsedIntoRange) {
	ObjectiveSample good = SampleAt(100, kNoPoint, kTeamRed, kTeamBlue, 0, kTeamRed);
	ParsedObjectiveSample parsed = ParseObjectiveSample(good);
	CHECK(parsed.problem.empty());
	CHECK(parsed.mapped == 0);

	ObjectiveSample wrong = SampleAt(100, -2, kTeamRed, 4, 0, kTeamRed);
	wrong.frontlinePoint = kMaxControlPoints;
	parsed = ParseObjectiveSample(wrong);
	CHECK(parsed.problem == "contested point -2 is not -1 to 7");
	CHECK(parsed.mapped == 3);
	CHECK(parsed.sample.contestedPoint == kNoPoint);
	CHECK(parsed.sample.frontlinePoint == kNoPoint);
	CHECK(parsed.sample.owners[1] == 0);
	CHECK(parsed.sample.owners[0] == kTeamRed);

	// Only parsed samples enter the store, so its readers never index out of range.
	Objective objective(ThreePointMap());
	bool threw = false;
	try {
		objective.AddSample(wrong);
	} catch (const std::invalid_argument &) {
		threw = true;
	}
	CHECK(threw);
	CHECK(objective.SampleCount() == 0);
	objective.AddSample(parsed.sample);
	CHECK(objective.ContestedPointAt(100) == kNoPoint);
}

TEST(CamerasWithLineOfSightPreferTheNearest) {
	MapInfo map = ThreePointMap();
	Vec3 target{1000, 0, 64};
	// Four cameras along -y looking at the target: two of point 1, two of none.
	for (float back : {900.0f, 400.0f, 1200.0f, 600.0f}) {
		MapCamera camera;
		camera.origin = {1000, -back, 64};
		camera.angles = {0, 90, 0};
		camera.point = back > 800.0f ? 1 : kNoPoint;
		map.cameras.push_back(camera);
	}
	Cameras cameras(map);
	OpenWorld world;
	CHECK(cameras.FindWithLineOfSight(world, target, kNoPoint) == 1);  // nearest of all
	CHECK(cameras.FindWithLineOfSight(world, target, 1) == 0);         // nearest of the point's
	CHECK(cameras.FindWithLineOfSight(world, target, 2) == 1);         // no camera of point 2
}
