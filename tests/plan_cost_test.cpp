// Copyright 2026 ETF2L Contributors, Dave
//
// What the planned rigs' director steps cost: the trace memo, the view's
// openness judged with as few rays as decide it, the judgments kept for a
// step, and the per-step trace budget with the work it leaves out.
#include <algorithm>
#include <stdexcept>
#include <vector>

#include "box_world.h"
#include "counting_world.h"
#include "scene_fixture.h"
#include "director/free_space.h"
#include "director/planned_rigs.h"
#include "director/trace_memo.h"
#include "test.h"

using namespace director;

namespace {

constexpr float kInterval = 0.015f;

// A room with a wall across its middle at x 0 up to y 1200, and a pillar.
test::BoxWorld RoomWithAWallAndAPillar() {
	test::BoxWorld world({-2000.0f, -2000.0f, 0.0f}, {2000.0f, 2000.0f, 1000.0f});
	world.AddBox({-20.0f, -2000.0f, 0.0f}, {20.0f, 1200.0f, 1000.0f});
	world.AddBox({-560.0f, -60.0f, 0.0f}, {-500.0f, 60.0f, 1000.0f});
	return world;
}

bool SameTrace(const Trace &a, const Trace &b) {
	return a.hit == b.hit && a.fraction == b.fraction && a.end == b.end && a.normal == b.normal;
}

bool Throws(void (*call)()) {
	try {
		call();
	} catch (const std::exception &) {
		return true;
	}
	return false;
}

}  // namespace

TEST(TheTraceMemoAnswersAsTheWorldAndCountsEachStep) {
	test::BoxWorld room = RoomWithAWallAndAPillar();
	test::CountingWorld world(room);
	TraceMemo memo(3);
	Vec3 from{-500.0f, 0.0f, 300.0f}, to{500.0f, 0.0f, 300.0f};
	Vec3 mins{-32.0f, -32.0f, -32.0f}, maxs{32.0f, 32.0f, 32.0f};

	memo.BeginStep(world, 100, 2);
	CHECK(SameTrace(memo.TraceRay(from, to, Mask::Visible), room.TraceRay(from, to, Mask::Visible)));
	CHECK(SameTrace(memo.TraceRay(from, to, Mask::Visible), room.TraceRay(from, to, Mask::Visible)));
	CHECK(world.traces == 1);  // the second answered from the memo
	CHECK(!memo.IsSpent());
	CHECK(SameTrace(memo.TraceHull(from, to, mins, maxs, Mask::SolidBrushOnly),
	                room.TraceHull(from, to, mins, maxs, Mask::SolidBrushOnly)));
	// Another box or mask is another trace.
	memo.TraceHull(from, to, mins, Vec3{32.0f, 32.0f, 31.0f}, Mask::SolidBrushOnly);
	CHECK(world.traces == 3);
	CHECK(memo.StepTraces() == 3);
	CHECK(memo.IsSpent());

	// The same tick continues the step; a new one starts a new count.
	memo.BeginStep(world, 100, 2);
	CHECK(memo.StepTraces() == 3);
	memo.BeginStep(world, 104, 2);
	CHECK(memo.StepTraces() == 0);
	CHECK(!memo.IsSpent());
	CHECK(memo.Stats().steps == 2);
	CHECK(memo.Stats().stepsAtBudget == 1);
	CHECK(memo.Stats().maxStepTraces == 3);
	CHECK(memo.Stats().passedTraces == 3);
	CHECK(memo.Stats().answeredTraces == 1);

	// Full at three answers: it forgets them and keeps the new one.
	CHECK(memo.KeptCount() == 3);
	memo.TraceRay(to, from, Mask::Visible);
	CHECK(memo.KeptCount() == 1);
	// Another world forgets the answers too.
	test::CountingWorld other(room);
	memo.BeginStep(other, 108, 2);
	CHECK(memo.IsBoundTo(other));
	CHECK(memo.KeptCount() == 0);

	CHECK(Throws([] { TraceMemo(0); }));
	CHECK(Throws([] {
		OpenWorld open;
		TraceMemo(4).BeginStep(open, 0, 0);
	}));
	CHECK(Throws([] { TraceMemo(4).TraceRay({}, {1.0f, 0.0f, 0.0f}, Mask::Visible); }));
}

namespace {

// A world with a door the Visible rays meet (an entity that moves, as the
// engine's hit-all filter sees it); hulls and SolidBrushOnly rays meet the
// world alone and never see it.
class WorldWithADoor : public World {
public:
	Trace TraceRay(Vec3, Vec3 end, Mask mask) const override {
		asked++;
		return mask == Mask::Visible && isClosed ? Hit(end) : Free(end);
	}
	Trace TraceHull(Vec3, Vec3 end, Vec3, Vec3, Mask) const override {
		asked++;
		return Free(end);
	}
	bool PointOutsideWorld(Vec3) const override { return false; }

	bool isClosed = false;
	mutable long asked = 0;

private:
	static Trace Free(Vec3 end) {
		Trace trace;
		trace.end = end;
		return trace;
	}
	static Trace Hit(Vec3 end) {
		Trace trace;
		trace.hit = true;
		trace.fraction = 0.5f;
		trace.end = end * 0.5f;
		return trace;
	}
};

}  // namespace

TEST(AVisibleAnswerIsKeptOnlyForItsStepAStaticOneForTheMap) {
	static_assert(IsStaticTrace(true, Mask::Visible) && IsStaticTrace(true, Mask::SolidBrushOnly) &&
	                  IsStaticTrace(false, Mask::SolidBrushOnly) && !IsStaticTrace(false, Mask::Visible),
	              "hulls and SolidBrushOnly rays meet the world alone");
	WorldWithADoor world;
	TraceMemo memo(64);
	Vec3 from{0.0f, 0.0f, 100.0f}, to{400.0f, 0.0f, 100.0f};
	Vec3 mins{-32.0f, -32.0f, -32.0f}, maxs{32.0f, 32.0f, 32.0f};

	memo.BeginStep(world, 100, 1000);
	CHECK(!memo.TraceRay(from, to, Mask::Visible).hit);
	memo.TraceHull(from, to, mins, maxs, Mask::SolidBrushOnly);
	memo.TraceRay(from, to, Mask::SolidBrushOnly);
	CHECK(world.asked == 3);
	CHECK(!memo.TraceRay(from, to, Mask::Visible).hit);
	CHECK(world.asked == 3);  // the same step keeps it

	// The door closes before the next step: the Visible ray is asked anew and
	// sees it; the static traces stay answered from the memo.
	world.isClosed = true;
	memo.BeginStep(world, 104, 1000);
	CHECK(memo.TraceRay(from, to, Mask::Visible).hit);
	CHECK(world.asked == 4);
	memo.TraceHull(from, to, mins, maxs, Mask::SolidBrushOnly);
	memo.TraceRay(from, to, Mask::SolidBrushOnly);
	CHECK(world.asked == 4);
	CHECK(memo.TraceRay(from, to, Mask::Visible).hit);
	CHECK(world.asked == 4);
	CHECK(memo.KeptCount() == 3);  // the renewed answer took its old slot
	CHECK(memo.StepTraces() == 1);
}

TEST(TheViewIsOpenExactlyWhenItsCoverageSaysSo) {
	test::BoxWorld room = RoomWithAWallAndAPillar();
	test::CountingWorld world(room);
	PlanTuning tuning;
	int open = 0, closed = 0;
	long earlyRays = 0, allRays = 0;
	for (float x = -1800.0f; x <= -100.0f; x += 170.0f) {
		for (float y = -900.0f; y <= 900.0f; y += 300.0f) {
			Vec3 camera{x, y, 250.0f};
			std::vector<Vec3> looks = {{-900.0f, 0.0f, 100.0f}, {-300.0f, 500.0f, 60.0f}, {-1500.0f, -700.0f, 400.0f}};
			bool isOne = SpotViewCoverage(camera, looks[0], room, tuning) <= tuning.spotMaxCovered;
			float mean = 0.0f;
			for (const Vec3 &look : looks) {
				mean += SpotViewCoverage(camera, look, room, tuning);
			}
			bool isMean = mean / 3.0f <= tuning.spotMaxCovered;

			long before = world.traces;
			CHECK(IsViewOpen(camera, {looks[0]}, world, tuning) == isOne);
			CHECK(IsViewOpen(camera, looks, world, tuning) == isMean);
			earlyRays += world.traces - before;
			allRays += 4 * 35;
			(isMean ? open : closed)++;
		}
	}
	CHECK(open > 0);
	CHECK(closed > 0);
	CHECK(earlyRays < allRays);  // the rays left out decided nothing

	// A best open spot is beaten only by an open one that scores more.
	SpotChoice<int> chosen;
	CHECK(chosen.CanTake(-100.0f));
	chosen.Offer(1, 10.0f, false);
	CHECK(chosen.CanTake(5.0f));  // an open one would win
	chosen.Offer(2, 8.0f, true);
	CHECK(!chosen.CanTake(8.0f));
	CHECK(chosen.CanTake(8.5f));
	bool threw = false;
	try {
		IsViewOpen({}, {}, room, tuning);
	} catch (const std::invalid_argument &) {
		threw = true;
	}
	CHECK(threw);
}

TEST(RouteSearchesStopOnceTheStepBudgetIsSpent) {
	test::BoxWorld room = RoomWithAWallAndAPillar();
	Vec3 from{-500.0f, 400.0f, 300.0f}, to{500.0f, 400.0f, 300.0f};
	std::vector<Vec3> route;

	FreeSpace space(64.0f, 10.0f, 3);
	RouteBudget ample;
	ample.cellsLeft = 100000;
	REQUIRE(space.Route(from, to, room, PlanTuning{}.routeMaxCells, route, &ample));
	CHECK(ample.cellsLeft < 100000);  // each expanded cell taken from it
	CHECK(space.StoppedSearches() == 0);

	// No cells left: no search, as if there were no way.
	FreeSpace fresh(64.0f, 10.0f, 3);
	RouteBudget none;
	none.cellsLeft = 0;
	CHECK(!fresh.Route(from, to, room, PlanTuning{}.routeMaxCells, route, &none));
	CHECK(fresh.StoppedSearches() == 2);  // the fine grid and the coarse one

	// The step's traces spent: the same.
	TraceMemo memo(1024);
	memo.BeginStep(room, 0, 1);
	memo.TraceRay(from, to, Mask::Visible);
	RouteBudget spent;
	spent.traces = &memo;
	FreeSpace third(64.0f, 10.0f);
	CHECK(!third.Route(from, to, memo, PlanTuning{}.routeMaxCells, route, &spent));
	CHECK(third.StoppedSearches() == 1);
}

TEST(TheMapsChokesAreFoundOverStepsWithinTheStepBudget) {
	// Two points on either side of a wall, the way between them through its
	// gap far off the straight line: the route costs thousands of traces.
	test::BoxWorld world = test::ChokedWorld();
	MapInfo map;
	map.points.push_back(ControlPoint{0, Vec3{-2500.0f, -2000.0f, 0.0f}, "a"});
	map.points.push_back(ControlPoint{1, Vec3{0.0f, -2000.0f, 0.0f}, "b"});
	Objective objective(map);
	Snapshots snapshots;
	Timeline timeline;
	Rigs rigs;
	PlanTuning tuning;
	PushPlan plan;

	// The rigs' free space; the chokes are searched in one of their own.
	FreeSpace planningSpace(tuning.gridCell, tuning.hull, tuning.gridCoarseFactor);

	// Without a meter: all in one go.
	ChokeMemo whole;
	FindPush(PlanInputs{snapshots, timeline, objective, rigs, world, kInterval, 1000, 1700, 700.0f, nullptr,
	                    &planningSpace, &whole},
	         kTeamRed, 900, 1000, tuning, plan);
	REQUIRE(whole.computed);
	REQUIRE(whole.chokes.size() > 2);  // the points' areas and the gap

	// With a budget of 100 traces a step: each step stops within one route
	// cell's work after it (26 neighbours tested and linked), and steps
	// later the same chokes are found.
	const int budget = 100;
	TraceMemo memo(static_cast<size_t>(tuning.traceMemoCapacity));
	ChokeMemo stepped;
	int steps = 0;
	int mostTraces = 0;
	for (int tick = 1000; !stepped.computed && steps < 5000; tick += 17, steps++) {
		memo.BeginStep(world, tick, budget);
		FindPush(PlanInputs{snapshots, timeline, objective, rigs, memo, kInterval, tick, tick + 700, 700.0f, &memo,
		                    &planningSpace, &stepped},
		         kTeamRed, tick - 100, tick, tuning, plan);
		mostTraces = std::max(mostTraces, memo.StepTraces());
	}
	REQUIRE(stepped.computed);
	CHECK(steps > 100);
	CHECK(mostTraces <= budget + 2 * 26);
	REQUIRE(stepped.chokes.size() == whole.chokes.size());
	for (size_t index = 0; index < whole.chokes.size(); index++) {
		CHECK(stepped.chokes[index].center == whole.chokes[index].center);
		CHECK(stepped.chokes[index].along == whole.chokes[index].along);
		CHECK(stepped.chokes[index].width == whole.chokes[index].width);
		CHECK(stepped.chokes[index].radius == whole.chokes[index].radius);
	}
}

TEST(ASpentStepBudgetKeepsOrShortensThePlan) {
	test::SceneFixture match;
	match.AddWalker(1, kTeamRed, kClassScout, {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 300.0f, 0, 0, 3000);
	PlanTuning tuning;
	tuning.stepTraceBudget = 1;
	PlannedRigs rigs(tuning);
	OpenWorld world;
	PlannedScene scene;
	scene.type = PlannedRigType::Follow;
	scene.subject = 1;
	auto inputsAt = [&](int broadcastTick) {
		PlanInputs plain = match.Inputs(broadcastTick, broadcastTick + 667);
		return PlanInputs{plain.snapshots,         plain.timeline,      plain.objective,
		                  plain.rigs,              rigs.PlanWorld(world), kInterval,
		                  broadcastTick,           plain.lookaheadTick, plain.captureRadius,
		                  rigs.Traces(world)};
	};

	// The first trace spends the budget: the plan ends at the near horizon.
	rigs.Begin(scene, 400);
	rigs.BeginStep(world, 400);
	PlanInputs first = inputsAt(400);
	rigs.Replan(first, 1300);
	int nearTick = 400 + first.Ticks(tuning.budgetNearSeconds);
	PlanPose last;
	REQUIRE(rigs.PoseAt(5000, last));
	CHECK(last.tick >= nearTick);
	CHECK(last.tick < nearTick + tuning.poseTicks);
	CHECK(rigs.BudgetStats().shortenedPlans == 1);

	// Spent before the next plan, and the plan reaches the near horizon: kept.
	rigs.BeginStep(world, 401);
	PlanInputs second = inputsAt(401);
	second.world.TraceRay({1.0f, 2.0f, 3.0f}, {4.0f, 5.0f, 6.0f}, Mask::Visible);
	REQUIRE(second.IsBudgetSpent());
	rigs.Replan(second, 1300);
	PlanPose kept;
	REQUIRE(rigs.PoseAt(5000, kept));
	CHECK(kept.tick == last.tick);
	CHECK(kept.origin == last.origin);
	CHECK(rigs.BudgetStats().keptPlans == 1);

	// Without a meter (a test's inputs) the budget never runs out.
	PlannedRigs unmetered(tuning);
	unmetered.Begin(scene, 400);
	unmetered.Replan(match.Inputs(400, 1067), 1300);
	REQUIRE(unmetered.PoseAt(5000, last));
	CHECK(last.tick > nearTick + 100);
	CHECK(unmetered.BudgetStats().shortenedPlans == 0);
}

TEST(AWorldSpotsQualityIsKeptForTheStepAndDeferredOnceTheBudgetIsSpent) {
	MapInfo map;
	map.name = "cp_constructed";
	Snapshots snapshots;
	Timeline timeline;
	Objective objective(map);
	Rigs causal;
	causal.State(kRigWide).running = true;
	causal.State(kRigWide).origin = {-800.0f, 0.0f, 400.0f};
	causal.State(kRigWide).look = {0.0f, 0.0f, 100.0f};
	for (int tick = 0; tick <= 1200; tick += 4) {
		causal.Record(kRigWide, tick);
		PlayerSample sample;
		sample.tick = tick;
		sample.origin = {100.0f, 50.0f, 0.0f};
		sample.team = kTeamRed;
		sample.alive = true;
		snapshots.Add(1, sample);
	}
	test::BoxWorld room({-3000.0f, -3000.0f, 0.0f}, {3000.0f, 3000.0f, 2000.0f});
	test::CountingWorld world(room);
	PlannedScene wide;
	wide.type = PlannedRigType::Wide;

	PlannedRigs rigs;
	PlanInputs plain{snapshots, timeline, objective, causal, world, kInterval, 400, 1066, 700.0f};
	float quality = rigs.WorldSpotQualityOf(plain, wide);
	long traced = world.traces;
	CHECK(traced > 0);
	CHECK(quality == WorldSpotQuality(plain, wide, rigs.Tuning()));
	world.traces = 0;
	CHECK(rigs.WorldSpotQualityOf(plain, wide) == quality);
	CHECK(world.traces == 0);  // kept for the step
	PlanInputs later{snapshots, timeline, objective, causal, world, kInterval, 404, 1070, 700.0f};
	rigs.WorldSpotQualityOf(later, wide);
	CHECK(world.traces > 0);  // a new step judges anew

	PlanTuning tight;
	tight.stepTraceBudget = 1;
	PlannedRigs budgeted(tight);
	budgeted.BeginStep(world, 400);
	PlanInputs metered{snapshots, timeline, objective, causal, budgeted.PlanWorld(world), kInterval,
	                   400,       1066,     700.0f,    budgeted.Traces(world)};
	metered.world.TraceRay({1.0f, 2.0f, 3.0f}, {4.0f, 5.0f, 6.0f}, Mask::Visible);
	CHECK(budgeted.WorldSpotQualityOf(metered, wide) == 0.0f);
	CHECK(budgeted.BudgetStats().deferredJudgments == 1);
}
