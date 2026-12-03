// Copyright 2026 ETF2L Contributors, Dave
//
// The planned rigs' infrastructure on constructed targets and worlds: the
// free space from players and the grid, routes around a wall, the planner
// core's limits and cuts, and the replanning from the last sent pose.
#include <cmath>
#include <vector>

#include "box_world.h"
#include "scene_fixture.h"
#include "director/free_space.h"
#include "director/planned_rigs.h"
#include "director/rig_math.h"
#include "director/rig_planner.h"
#include "director/snapshots.h"
#include "test.h"

using namespace director;

namespace {

constexpr float kInterval = 0.015f;

// A room 4000 units wide with a wall across its middle at x 0, from y -2000
// up to y 1200, so the way from one side to the other goes around its end.
test::BoxWorld WalledRoom() {
	test::BoxWorld world({-2000.0f, -2000.0f, 0.0f}, {2000.0f, 2000.0f, 1000.0f});
	world.AddBox({-20.0f, -2000.0f, 0.0f}, {20.0f, 1200.0f, 1000.0f});
	return world;
}

float PoseSeconds(const PlanTuning &tuning) {
	return static_cast<float>(tuning.poseTicks) * kInterval;
}

// Every pose after the first within the speed and turn limits, and none
// jumped; returns the largest speed seen.
float CheckWithinLimits(const std::vector<PlanPose> &poses, const PlanLimits &limits, const PlanTuning &tuning) {
	float fastest = 0.0f;
	for (size_t index = 1; index < poses.size(); index++) {
		float seconds = static_cast<float>(poses[index].tick - poses[index - 1].tick) * kInterval;
		float speed = Distance(poses[index].origin, poses[index - 1].origin) / seconds;
		Vec3 before = Normalize(poses[index - 1].look - poses[index - 1].origin);
		Vec3 after = Normalize(poses[index].look - poses[index].origin);
		float turn = DegreesBetween(before, after) / seconds;
		CHECK(speed <= limits.speed * 1.001f);
		CHECK(turn <= limits.turn * 1.01f);
		CHECK(!poses[index].jumped);
		fastest = std::max(fastest, speed);
	}
	(void)tuning;
	return fastest;
}

bool PathIsClear(const std::vector<PlanPose> &poses, const World &world, float hull) {
	FreeSpace space(64.0f, hull);
	for (size_t index = 1; index < poses.size(); index++) {
		if (!space.IsClear(poses[index - 1].origin, poses[index].origin, world)) {
			return false;
		}
	}
	return true;
}

}  // namespace

TEST(FreeSpaceMarksWherePlayersStood) {
	OpenWorld world;
	FreeSpace space(64.0f, 10.0f);
	space.AddPlayerAt({100.0f, 100.0f, 0.0f});
	CHECK(space.PlayerCellCount() == 2);  // feet and chest share a cell, the eyes are in the next
	Vec3 point;
	CHECK(space.IsFree(space.CellOf({100.0f, 100.0f, 40.0f}), world, point));
	CHECK(point == (Vec3{100.0f, 100.0f, 12.0f}));
	CHECK(space.TracedCellCount() == 0);

	Snapshots snapshots;
	PlayerSample sample;
	sample.tick = 10;
	sample.alive = true;
	sample.team = kTeamRed;
	sample.origin = {1000.0f, 0.0f, 0.0f};
	snapshots.Add(1, sample);
	sample.tick = 20;
	sample.origin = {2000.0f, 0.0f, 0.0f};
	snapshots.Add(1, sample);
	space.AddPlayersUpTo(snapshots, 15);
	CHECK(space.PlayersTakenUpTo() == 15);
	CHECK(space.PlayerCellCount() == 4);
	space.AddPlayersUpTo(snapshots, 20);
	CHECK(space.PlayerCellCount() == 6);
}

TEST(FreeSpaceTestsTheGridWhereNoPlayerWas) {
	test::BoxWorld world = WalledRoom();
	FreeSpace space(64.0f, 10.0f);
	Vec3 point;
	CHECK(space.IsFree(space.CellOf({500.0f, 500.0f, 500.0f}), world, point));
	CHECK(!space.IsFree(space.CellOf({0.0f, 0.0f, 1500.0f}), world, point));   // outside the room
	CHECK(space.TracedCellCount() == 2);
	CHECK(space.IsFree(space.CellOf({500.0f, 500.0f, 500.0f}), world, point));
	CHECK(space.TracedCellCount() == 2);  // kept
	CHECK(!space.Fits({0.0f, 0.0f, 500.0f}, world));  // inside the wall
	CHECK(!space.Fits({-25.0f, 0.0f, 500.0f}, world));  // the box touches it
	CHECK(space.Fits({-35.0f, 0.0f, 500.0f}, world));
}

TEST(FreeSpaceTakesAPositionFarBeyondTheWorld) {
	// The extension takes any finite player position: one far beyond the
	// world lands in the outermost cell, a world's own cells stay as they are.
	test::BoxWorld world = WalledRoom();
	FreeSpace space(64.0f, 10.0f);
	GridCell far = space.CellOf({1e30f, -1e30f, std::nanf("")});
	CHECK(far.x == (1 << 17) - 1);
	CHECK(far.y == -((1 << 17) - 1));
	CHECK(far.z == -((1 << 17) - 1));
	GridCell near = space.CellOf({-100.0f, 127.0f, 64.0f});
	CHECK(near.x == -2 && near.y == 1 && near.z == 1);
	space.AddPlayerAt({1e30f, 0.0f, 0.0f});
	Vec3 place;
	CHECK(!space.NearestFit({1e30f, 0.0f, 0.0f}, world, place));
}

TEST(RouteGoesAroundAWall) {
	test::BoxWorld world = WalledRoom();
	FreeSpace space(64.0f, 10.0f, 3);
	Vec3 from{-500.0f, 0.0f, 300.0f}, to{500.0f, 0.0f, 300.0f};
	CHECK(!space.IsClear(from, to, world));
	std::vector<Vec3> route;
	REQUIRE(space.Route(from, to, world, PlanTuning{}.routeMaxCells, route));
	REQUIRE(route.size() >= 3);
	CHECK(route.front() == from);
	CHECK(route.back() == to);
	for (size_t index = 1; index < route.size(); index++) {
		CHECK(space.IsClear(route[index - 1], route[index], world));
	}
	// Around the wall's end at y 1200: the way passes beyond it.
	float furthest = 0.0f;
	for (const Vec3 &point : route) {
		furthest = std::max(furthest, point.y);
	}
	CHECK(furthest > 1200.0f);
	CHECK(FreeSpace::LengthOf(route) > 2400.0f);

	// A clear way is one straight leg.
	REQUIRE(space.Route(from, {-500.0f, 800.0f, 300.0f}, world, 100, route));
	CHECK(route.size() == 2);
}

TEST(RouteGivesUpWithoutAWay) {
	test::BoxWorld world({-2000.0f, -2000.0f, 0.0f}, {2000.0f, 2000.0f, 1000.0f});
	world.AddBox({-20.0f, -2000.0f, 0.0f}, {20.0f, 2000.0f, 1000.0f});  // wall to wall
	FreeSpace space(64.0f, 10.0f);
	std::vector<Vec3> route;
	CHECK(!space.Route({-500.0f, 0.0f, 300.0f}, {500.0f, 0.0f, 300.0f}, world, 3000, route));
}

TEST(PlannerKeepsTheLimitsOnAFastTarget) {
	OpenWorld world;
	PlanTuning tuning;
	FreeSpace space(tuning.gridCell, tuning.hull, tuning.gridCoarseFactor);
	PathRequest request;
	request.limits = tuning.wideLimits;
	request.tickInterval = kInterval;
	request.startsShot = true;
	// A target circling at 1500 units per second whose look swings round.
	for (int index = 0; index < 200; index++) {
		float seconds = static_cast<float>(index) * PoseSeconds(tuning);
		PlanTarget target;
		target.valid = true;
		target.origin = {std::cos(seconds * 3.0f) * 500.0f, std::sin(seconds * 3.0f) * 500.0f, 300.0f};
		target.look = target.origin + Vec3{std::cos(seconds * 8.0f), std::sin(seconds * 8.0f), 0.0f} * 400.0f;
		target.anchor = target.origin;
		request.targets.push_back(target);
	}
	std::vector<PlanPose> poses = PlanPath(request, space, world, tuning);
	REQUIRE(poses.size() == 200);
	CHECK(poses[0].jumped);
	CHECK(poses[0].cause == RigJump::Start);
	CHECK(poses[0].origin == request.targets[0].origin);
	CHECK(poses[1].tick == tuning.poseTicks);
	float fastest = CheckWithinLimits(poses, request.limits, tuning);
	CHECK(fastest > 0.9f * request.limits.speed);  // it does try to keep up
}

TEST(PlannerFollowsASlowTargetClosely) {
	OpenWorld world;
	PlanTuning tuning;
	FreeSpace space(tuning.gridCell, tuning.hull, tuning.gridCoarseFactor);
	PathRequest request;
	request.limits = tuning.wideLimits;
	request.tickInterval = kInterval;
	request.startsShot = true;
	for (int index = 0; index < 100; index++) {
		float seconds = static_cast<float>(index) * PoseSeconds(tuning);
		PlanTarget target;
		target.valid = true;
		target.origin = {300.0f * seconds, 0.0f, 200.0f};
		target.look = target.origin + Vec3{0.0f, 500.0f, -100.0f};
		target.anchor = target.look;
		request.targets.push_back(target);
	}
	std::vector<PlanPose> poses = PlanPath(request, space, world, tuning);
	REQUIRE(poses.size() == 100);
	CheckWithinLimits(poses, request.limits, tuning);
	CHECK(Distance(poses.back().origin, request.targets.back().origin) < 5.0f);
	CHECK(DegreesBetween(poses.back().direction, Normalize(request.targets.back().look - poses.back().origin)) < 1.0f);
}

TEST(PlannerFliesAroundAWall) {
	test::BoxWorld world = WalledRoom();
	PlanTuning tuning;
	FreeSpace space(tuning.gridCell, tuning.hull, tuning.gridCoarseFactor);
	PathRequest request;
	request.limits = tuning.wideLimits;
	request.tickInterval = kInterval;
	request.startsShot = true;
	// From one side of the wall to a spot behind it, 1000 units away in a
	// straight line and about 2600 around the wall's end: a flight of 4.5 s
	// at 576 units per second is too long, so max_flight is raised here.
	tuning.maxFlightSeconds = 8.0f;
	PlanTarget start;
	start.valid = true;
	start.origin = {-500.0f, 0.0f, 300.0f};
	start.look = {-500.0f, 500.0f, 300.0f};
	start.anchor = start.origin;
	PlanTarget behind = start;
	behind.origin = {500.0f, 0.0f, 300.0f};
	behind.look = {500.0f, 500.0f, 300.0f};
	behind.anchor = behind.origin;
	request.targets.push_back(start);
	for (int index = 0; index < 160; index++) {
		request.targets.push_back(behind);
	}
	std::vector<PlanPose> poses = PlanPath(request, space, world, tuning);
	REQUIRE(poses.size() == 161);
	CheckWithinLimits(poses, request.limits, tuning);
	CHECK(PathIsClear(poses, world, tuning.hull));
	CHECK(Distance(poses.back().origin, behind.origin) < 10.0f);
}

TEST(PlannerCutsWhenTheFlightIsTooLong) {
	test::BoxWorld world = WalledRoom();
	PlanTuning tuning;
	FreeSpace space(tuning.gridCell, tuning.hull, tuning.gridCoarseFactor);
	PathRequest request;
	request.limits = tuning.wideLimits;
	request.tickInterval = kInterval;
	request.startsShot = true;
	PlanTarget start;
	start.valid = true;
	start.origin = {-500.0f, 0.0f, 300.0f};
	start.look = {-500.0f, 500.0f, 300.0f};
	start.anchor = start.origin;
	PlanTarget behind = start;
	behind.origin = {500.0f, 0.0f, 300.0f};
	behind.anchor = behind.origin;
	behind.look = {500.0f, 500.0f, 300.0f};
	request.targets = {start, behind, behind, behind, behind, behind, behind};
	// Around the wall is about 2600 units: over 4 s at the speed limit.
	std::vector<PlanPose> poses = PlanPath(request, space, world, tuning);
	REQUIRE(poses.size() == 7);
	int jumps = 0;
	for (size_t index = 1; index < poses.size(); index++) {
		jumps += poses[index].jumped ? 1 : 0;
	}
	CHECK(jumps == 1);
	CHECK(poses.back().origin == behind.origin);

	// Far away in the open: a cut too.
	OpenWorld open;
	behind.origin = {5000.0f, 0.0f, 300.0f};
	behind.anchor = behind.origin;
	request.targets = {start, behind, behind};
	poses = PlanPath(request, space, open, tuning);
	REQUIRE(poses.size() == 3);
	CHECK(poses[1].jumped);
	CHECK(poses[1].cause == RigJump::NewScene);
}

TEST(PlannerRidesWithItsAnchor) {
	OpenWorld world;
	PlanTuning tuning;
	FreeSpace space(tuning.gridCell, tuning.hull, tuning.gridCoarseFactor);
	PathRequest request;
	request.limits = tuning.followLimits;
	REQUIRE(request.limits.relativeToAnchor);
	request.tickInterval = kInterval;
	request.startsShot = true;
	// A player flying at 1200 units per second with the camera behind them.
	for (int index = 0; index < 60; index++) {
		float seconds = static_cast<float>(index) * PoseSeconds(tuning);
		PlanTarget target;
		target.valid = true;
		target.anchor = {1200.0f * seconds, 0.0f, 300.0f};
		target.origin = target.anchor - Vec3{125.0f, 0.0f, -14.0f};
		target.look = target.anchor + Vec3{600.0f, 0.0f, 0.0f};
		request.targets.push_back(target);
	}
	std::vector<PlanPose> poses = PlanPath(request, space, world, tuning);
	REQUIRE(poses.size() == 60);
	for (size_t index = 0; index < poses.size(); index++) {
		CHECK(Distance(poses[index].origin, request.targets[index].origin) < 1.0f);
	}
}

namespace {

// A room with a floor and a wall whose face is the plane x 0, standing from
// y -2000 to 2000.
test::BoxWorld RoomWithAWallAtXZero() {
	test::BoxWorld world({-2000.0f, -2000.0f, 0.0f}, {2000.0f, 2000.0f, 1000.0f});
	world.AddBox({-2000.0f, -2000.0f, -100.0f}, {2000.0f, 2000.0f, 0.0f});
	world.AddBox({0.0f, -2000.0f, 0.0f}, {40.0f, 2000.0f, 1000.0f});
	return world;
}

}  // namespace

TEST(FreeSpaceTestsTheBoxWherePlayersStood) {
	test::BoxWorld world = RoomWithAWallAtXZero();
	PlanTuning tuning;
	FreeSpace space(tuning.gridCell, tuning.hull);
	// A player against the wall, 20 units from it: the camera's box does not
	// fit at the player's chest, but at the center of the chest's cell.
	space.AddPlayerAt({-20.0f, 100.0f, 0.0f});
	Vec3 point;
	REQUIRE(space.IsFree(space.CellOf({-20.0f, 100.0f, 40.0f}), world, point));
	CHECK(point != (Vec3{-20.0f, 100.0f, 12.0f}));
	CHECK(space.Fits(point, world));
	CHECK(point.x <= -tuning.hull);
	// In the open the player's own point is taken.
	space.AddPlayerAt({-500.0f, 100.0f, 0.0f});
	REQUIRE(space.IsFree(space.CellOf({-500.0f, 100.0f, 68.0f}), world, point));
	CHECK(point == (Vec3{-500.0f, 100.0f, 68.0f}));
}

TEST(PlannerKeepsItsClearanceFromWalls) {
	test::BoxWorld world = RoomWithAWallAtXZero();
	PlanTuning tuning;
	REQUIRE(tuning.hull == 32.0f);
	FreeSpace space(tuning.gridCell, tuning.hull, tuning.gridCoarseFactor);
	PathRequest request;
	request.limits = tuning.pushLimits;
	request.tickInterval = kInterval;
	request.startsShot = true;
	// A world rig's spot sliding along the wall 15 units from it, its look
	// point out in the room.
	for (int index = 0; index < 100; index++) {
		float seconds = static_cast<float>(index) * PoseSeconds(tuning);
		PlanTarget target;
		target.valid = true;
		target.look = {-600.0f, 200.0f * seconds, 100.0f};
		target.anchor = target.look;
		target.origin = {-15.0f, 200.0f * seconds, 200.0f};
		request.targets.push_back(target);
	}
	KeepTargetsClear(request.targets, space, world, tuning.HullOf(request.limits), tuning.worldMinReach);
	std::vector<PlanPose> poses = PlanPath(request, space, world, tuning);
	REQUIRE(poses.size() == 100);
	CheckWithinLimits(poses, request.limits, tuning);
	CHECK(PathIsClear(poses, world, tuning.hull));
	for (const PlanPose &pose : poses) {
		CHECK(pose.origin.x <= -tuning.hull + 0.1f);
		CHECK(pose.origin.x > -tuning.hull - 2.0f);  // as near as the clearance allows
	}
}

TEST(PlannerRidesWithItsAnchorAlongAWall) {
	test::BoxWorld world = RoomWithAWallAtXZero();
	PlanTuning tuning;
	FreeSpace space(tuning.gridCell, tuning.hull, tuning.gridCoarseFactor);
	PathRequest request;
	request.limits = tuning.followLimits;
	request.tickInterval = kInterval;
	request.startsShot = true;
	// A player running along the wall 24 units from it (touching it), the
	// camera over the shoulder 125 back: the follow rig keeps the causal
	// rigs' clearance, so the wall does not pull it into the player's head.
	for (int index = 0; index < 60; index++) {
		float seconds = static_cast<float>(index) * PoseSeconds(tuning);
		PlanTarget target;
		target.valid = true;
		target.anchor = {-24.0f, 300.0f * seconds, 64.0f};
		target.origin = target.anchor - Vec3{0.0f, 125.0f, -14.0f};
		target.look = target.anchor + Vec3{0.0f, 600.0f, 0.0f};
		request.targets.push_back(target);
	}
	KeepTargetsClear(request.targets, space, world, tuning.HullOf(request.limits), 0.0f);
	std::vector<PlanPose> poses = PlanPath(request, space, world, tuning);
	REQUIRE(poses.size() == 60);
	for (size_t index = 0; index < poses.size(); index++) {
		CHECK(Distance(poses[index].origin, request.targets[index].origin) < 1.0f);
		CHECK(RigBoxFits(world, poses[index].origin, tuning.anchorRideHull));
	}
}

TEST(ViewCoverageSeesWallsInFrontNotTheFloor) {
	test::BoxWorld world = RoomWithAWallAtXZero();
	PlanTuning tuning;
	// Facing the wall 100 units away: it fills the view.
	CHECK(ViewCoverage({-100.0f, 0.0f, 300.0f}, {0.0f, 0.0f, 300.0f}, world, 256.0f) == 1.0f);
	// Facing away from it, looking down at the floor: open.
	CHECK(ViewCoverage({-100.0f, 0.0f, 300.0f}, {-600.0f, 0.0f, 0.0f}, world, 1200.0f) == 0.0f);
	// A pillar between the camera and its look point covers part of the view.
	world.AddBox({-560.0f, -60.0f, 0.0f}, {-500.0f, 60.0f, 1000.0f});
	float covered = ViewCoverage({-400.0f, 0.0f, 100.0f}, {-1200.0f, 0.0f, 100.0f}, world, 800.0f);
	CHECK(covered > 0.0f);
	CHECK(covered < 1.0f);
	CHECK(SpotViewCoverage({-400.0f, 0.0f, 100.0f}, {-1200.0f, 0.0f, 100.0f}, world, tuning) > tuning.spotMaxCovered);
	CHECK(SpotViewCoverage({-400.0f, 400.0f, 100.0f}, {-1200.0f, 400.0f, 100.0f}, world, tuning) == 0.0f);
}

TEST(SpotChoicePrefersAnOpenView) {
	SpotChoice<int> chosen;
	CHECK(!chosen.Found());
	chosen.Offer(1, 50.0f, false);
	chosen.Offer(2, 10.0f, true);
	chosen.Offer(3, 40.0f, false);
	REQUIRE(chosen.Found());
	CHECK(chosen.Best() == 2);  // open beats a higher score
	chosen.Offer(4, 20.0f, true);
	CHECK(chosen.Best() == 4);
	SpotChoice<int> closed;
	closed.Offer(1, 5.0f, false);
	closed.Offer(2, 9.0f, false);
	CHECK(closed.Best() == 2);  // without an open one, the best scored
}

TEST(PlannerContinuesFromTheLastSentPose) {
	OpenWorld world;
	PlanTuning tuning;
	FreeSpace space(tuning.gridCell, tuning.hull, tuning.gridCoarseFactor);
	PathRequest first;
	first.limits = tuning.wideLimits;
	first.tickInterval = kInterval;
	first.startsShot = true;
	for (int index = 0; index < 50; index++) {
		PlanTarget target;
		target.valid = true;
		target.origin = {static_cast<float>(index) * 20.0f, 0.0f, 300.0f};
		target.look = target.origin + Vec3{0.0f, 400.0f, 0.0f};
		target.anchor = target.origin;
		first.targets.push_back(target);
	}
	std::vector<PlanPose> planned = PlanPath(first, space, world, tuning);
	REQUIRE(planned.size() == 50);

	// A replan from pose 20: the same targets give the same rest.
	PathRequest again = first;
	again.startsShot = false;
	again.start = planned[20];
	again.targets.assign(first.targets.begin() + 20, first.targets.end());
	std::vector<PlanPose> replanned = PlanPath(again, space, world, tuning);
	REQUIRE(replanned.size() == 29);
	CHECK(replanned[0].tick == planned[21].tick);
	CHECK(Distance(replanned[0].origin, planned[21].origin) < 0.01f);
	CHECK(Distance(replanned.back().origin, planned.back().origin) < 0.01f);
	CHECK(!replanned[0].jumped);
}

TEST(PlannedRigsReplanFromTheLastSentPose) {
	test::SceneFixture match;
	// A player running along x at 400 u/s, then turning round.
	for (int tick = 0; tick <= 3000; tick += 4) {
		float seconds = static_cast<float>(tick) * kInterval;
		float x = seconds < 10.0f ? 400.0f * seconds : 4000.0f - 400.0f * (seconds - 10.0f);
		PlayerSample sample;
		sample.tick = tick;
		sample.origin = {x, 0.0f, 0.0f};
		sample.angles[1] = seconds < 10.0f ? 0.0f : 180.0f;
		sample.team = kTeamRed;
		sample.playerClass = kClassScout;
		sample.alive = true;
		sample.onGround = true;
		match.AddSample(1, sample);
	}
	PlanTuning tuning;
	PlannedRigs rigs(tuning);
	OpenWorld world;
	PlannedScene scene;
	scene.type = PlannedRigType::Follow;
	scene.subject = 1;
	rigs.Begin(scene, 400);
	std::vector<PlanPose> sent;
	for (int broadcastTick = 400; broadcastTick <= 1200; broadcastTick += 17) {
		rigs.TakeSentPoses(broadcastTick, world, sent);
		rigs.Begin(scene, broadcastTick);  // the same scene goes on
		rigs.Replan(match.Inputs(broadcastTick, broadcastTick + 667), 1300);
	}
	REQUIRE(sent.size() > 150);
	CHECK(sent.front().tick == 400);
	CHECK(sent.front().jumped);
	for (size_t index = 1; index < sent.size(); index++) {
		CHECK(sent[index].tick == sent[index - 1].tick + tuning.poseTicks);
		CHECK(!sent[index].jumped);
		Vec3 before = Normalize(sent[index - 1].look - sent[index - 1].origin);
		Vec3 after = Normalize(sent[index].look - sent[index].origin);
		CHECK(DegreesBetween(before, after) / (tuning.poseTicks * kInterval) <= tuning.followLimits.turn * 1.01f);
	}
	// It turns round with the player, over the shoulder behind them.
	PlanPose last = sent.back();
	PlayerSample player;
	REQUIRE(match.Snapshots().GetInterpolated(1, last.tick, player));
	CHECK(last.origin.x > player.origin.x);
	CHECK(Distance(last.origin, player.origin) < 250.0f);

	// A cut to another scene starts anew.
	PlannedScene other = scene;
	other.subject = 2;
	rigs.Begin(other, 1300);
	PlanPose pose;
	CHECK(!rigs.PoseAt(1300, pose));
}

TEST(PlannedRigsGiveEveryFrameAPose) {
	test::SceneFixture match;
	match.AddWalker(1, kTeamRed, kClassScout, {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 300.0f, 0, 0, 2000);
	PlanTuning tuning;
	PlannedRigs rigs(tuning);
	OpenWorld world;
	PlannedScene scene;
	scene.type = PlannedRigType::Follow;
	scene.subject = 1;
	Vec3 origin;
	Vec3 look;
	CHECK(!rigs.FramePoseAt(400, origin, look));  // nothing on air

	rigs.Begin(scene, 400);
	rigs.Replan(match.Inputs(400, 1067), 1300);
	PlanPose first;
	PlanPose second;
	REQUIRE(rigs.PoseAt(400 + tuning.poseTicks * 2, second));
	REQUIRE(rigs.PoseAt(400, first));
	// Before the plan's first pose the rig holds it, there for the cut.
	REQUIRE(rigs.FramePoseAt(380, origin, look));
	CHECK(Distance(origin, first.origin) < 0.01f);

	// Between two poses on the line from one to the next.
	PlanPose before;
	REQUIRE(rigs.PoseAt(400 + tuning.poseTicks, before));
	REQUIRE(rigs.FramePoseAt(before.tick + tuning.poseTicks / 2, origin, look));
	Vec3 middle = before.origin + (second.origin - before.origin) * 0.5f;
	CHECK(Distance(origin, middle) < 0.01f);

	// Once poses went on air, no frame before the last sent one has a pose.
	std::vector<PlanPose> sent;
	rigs.TakeSentPoses(500, world, sent);
	REQUIRE(!sent.empty());
	CHECK(!rigs.FramePoseAt(sent.back().tick - 1, origin, look));
	CHECK(rigs.FramePoseAt(sent.back().tick + 1, origin, look));
}

TEST(APlannedShotStartsAtItsFirstValidTarget) {
	OpenWorld world;
	PlanTuning tuning;
	FreeSpace space(tuning.gridCell, tuning.hull, tuning.gridCoarseFactor);
	PathRequest request;
	request.startsShot = true;
	request.start.tick = 1000;
	request.limits = tuning.pointLimits;
	request.tickInterval = kInterval;
	for (int index = 0; index < 6; index++) {
		PlanTarget target;
		target.valid = index >= 2;
		target.origin = {1500.0f, 0.0f, 0.0f};
		target.look = {1600.0f, 0.0f, 0.0f};
		target.anchor = target.look;
		request.targets.push_back(target);
	}
	std::vector<PlanPose> poses = PlanPath(request, space, world, tuning);
	// No pose before the first valid target (none from the world's origin):
	// the shot starts there with a cut.
	REQUIRE(poses.size() == 4);
	CHECK(poses[0].tick == 1000 + 2 * tuning.poseTicks);
	CHECK(poses[0].jumped);
	CHECK(poses[0].cause == RigJump::Start);
	CHECK(poses[0].origin == (Vec3{1500.0f, 0.0f, 0.0f}));
	CHECK(!poses[1].jumped);

	// The planned rigs send nothing before the subject is there, and the
	// first pose they send is the cut, never a tick already broadcast.
	test::SceneFixture match;
	match.AddWalker(1, kTeamRed, kClassScout, {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 200.0f, 600, 600, 2000);
	PlannedRigs rigs(tuning);
	PlannedScene scene;
	scene.type = PlannedRigType::Follow;
	scene.subject = 1;
	rigs.Begin(scene, 400);
	std::vector<PlanPose> sent;
	for (int broadcastTick = 400; broadcastTick <= 1000; broadcastTick += 17) {
		size_t before = sent.size();
		rigs.TakeSentPoses(broadcastTick, world, sent);
		rigs.Begin(scene, broadcastTick);
		// The fixture's lookahead stops short of the subject's first sample
		// until broadcast tick 502.
		rigs.Replan(match.Inputs(broadcastTick, broadcastTick + 100), 1100);
		for (size_t index = before; index < sent.size(); index++) {
			CHECK(sent[index].tick >= broadcastTick - 17);
		}
	}
	REQUIRE(!sent.empty());
	CHECK(sent.front().tick >= 600);
	CHECK(sent.front().jumped);
	CHECK(sent.front().cause == RigJump::Start);
	CHECK(sent.front().usable);
}

TEST(SentPlannedPosesAreUsableAsTheCausalRigsAre) {
	test::BoxWorld world = WalledRoom();
	PlanPose pose;
	pose.origin = {-500.0f, 0.0f, 300.0f};
	pose.targetLook = {500.0f, 0.0f, 300.0f};
	pose.targetAnchor = {-500.0f, 30.0f, 300.0f};
	CHECK(!IsPlannedPoseUsable(pose, PlannedRigType::Wide, world));  // no target there
	pose.hasTarget = true;
	CHECK(!IsPlannedPoseUsable(pose, PlannedRigType::Wide, world));  // the wall hides the look point
	CHECK(!IsPlannedPoseUsable(pose, PlannedRigType::Follow, world));  // 30 units from the eyes
	pose.targetAnchor = {-500.0f, 40.0f, 300.0f};
	CHECK(IsPlannedPoseUsable(pose, PlannedRigType::Follow, world));
	pose.targetLook = {-500.0f, 800.0f, 300.0f};
	CHECK(IsPlannedPoseUsable(pose, PlannedRigType::Push, world));
	pose.origin = {0.0f, 0.0f, 300.0f};  // inside the wall
	CHECK(!IsPlannedPoseUsable(pose, PlannedRigType::Point, world));
}

TEST(FreeSpaceNeverMovesTheTracedPointOfAFreeCell) {
	// A block over the cell around (160, 160) up to y 162: the cell's center
	// is solid, its far side open.
	test::BoxWorld world({-2000.0f, -2000.0f, 0.0f}, {2000.0f, 2000.0f, 1000.0f});
	world.AddBox({100.0f, 100.0f, 0.0f}, {192.0f, 162.0f, 1000.0f});
	FreeSpace space(64.0f, 10.0f);
	Vec3 point;
	GridCell open = space.CellOf({32.0f, 32.0f, 96.0f});
	REQUIRE(space.IsFree(open, world, point));
	Vec3 center = point;
	CHECK(center == space.CenterOf(open));
	// A player in the cell later: its traced center stays its point.
	space.AddPlayerAt({10.0f, 10.0f, 28.0f});
	REQUIRE(space.IsFree(open, world, point));
	CHECK(point == center);

	// A cell solid at its center takes a player's point and is tested there.
	GridCell blocked = space.CellOf({160.0f, 160.0f, 96.0f});
	CHECK(!space.IsFree(blocked, world, point));
	space.AddPlayerAt({160.0f, 180.0f, 28.0f});  // its chest at z 68, in the open part
	REQUIRE(space.IsFree(blocked, world, point));
	CHECK(point == (Vec3{160.0f, 180.0f, 68.0f}));
}
