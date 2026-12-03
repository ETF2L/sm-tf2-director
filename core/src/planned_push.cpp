// Copyright 2026 ETF2L Contributors, Dave
//
// The push rig: a team's push through the choke before a contested point,
// from behind its medic, flying over the pushing players into the spot that
// sees the most players of both teams for the rest of the push.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>

#include "director/candidates.h"
#include "director/planned_rigs.h"
#include "director/rig_math.h"
#include "director/timeline_log.h"
#include "director/world.h"
#include "rig_shared.h"

namespace director {

namespace {

// A push's motion is looked at this step: the passages through a choke that
// start it, the moves through it and its end conditions.
constexpr float kPushStepSeconds = 0.25f;
// The route to the point is measured for its choke every this many units,
// away from its ends by this share of its length.
constexpr float kChokeSampleUnits = 16.0f;
constexpr float kChokeEndShare = 0.1f;
// A choke route's search cut short by the step's trace budget again and
// again ends as one without a route once its searches sent this many
// traces: 28 times the most any step of the recorded matches sent (36601),
// within which each of their maps found all its chokes, so no route of a
// real map ends so.
constexpr long kChokeSearchMaxTraces = 1L << 20;
// A team's side on a single point: where its players stand this long after
// the round start, respawned.
constexpr float kStartPlaceSeconds = 2.0f;
// The spots of the push's second part: around the fight, at these
// distances and pitches.
constexpr int kSpotYaws = 12;
// As shares of pushOverviewDistance and pushOverviewPitch.
constexpr float kSpotDistanceShares[] = {0.7f, 1.0f, 0.5f};
constexpr float kSpotPitchShares[] = {1.0f, 0.6f, 0.3f};
// The medic's movement is his way over this long.
constexpr float kMovementSeconds = 0.5f;
constexpr float kMedicWeight = 4.0f;
// A push's scene key: its start tick times this plus its team, unique for
// every team number and positive for every tick a log may hold.
constexpr int64_t kPushKeyPerTick = 4;
static_assert(kTeamBlue < kPushKeyPerTick, "a push's team must fit below its start tick in the key");
static_assert(int64_t{kMaxLogTick} <= (std::numeric_limits<int64_t>::max() - kTeamBlue) / kPushKeyPerTick,
              "a push's key must hold every tick a log may hold");

int TeamAlive(const Snapshots &snapshots, int team, int tick) {
	int alive = 0;
	for (int client = 1; client <= kMaxPlayers; client++) {
		PlayerSample sample;
		alive += snapshots.GetAt(client, tick, sample) && sample.alive && sample.team == team ? 1 : 0;
	}
	return alive;
}

// The team's centroid at tick within radius of place; returns the count.
int TeamCentroid(const Snapshots &snapshots, int team, int tick, Vec3 place, float radius, Vec3 &centroid) {
	Vec3 sum;
	int count = 0;
	for (int client = 1; client <= kMaxPlayers; client++) {
		PlayerSample sample;
		if (!snapshots.GetInterpolated(client, tick, sample) || !sample.alive || sample.team != team ||
		    Distance(sample.origin, place) > radius) {
			continue;
		}
		sum = sum + sample.origin;
		count++;
	}
	centroid = count > 0 ? sum * (1.0f / static_cast<float>(count)) : place;
	return count;
}

// The middle of the fight at tick: both teams' players near the point.
Vec3 FightCenter(const PlanInputs &inputs, const PlannedScene &scene, int tick, const PlanTuning &tuning) {
	Vec3 sum;
	int count = 0;
	for (int team = kTeamRed; team <= kTeamBlue; team++) {
		Vec3 centroid;
		int members = TeamCentroid(inputs.snapshots, team, tick, scene.place, tuning.pushRadius, centroid);
		sum = sum + centroid * static_cast<float>(members);
		count += members;
	}
	Vec3 center = count > 0 ? sum * (1.0f / static_cast<float>(count)) : scene.place;
	center.z += kEyeHeight;
	return center;
}

// The width of the passage at point across along: how far the world lets a
// ray go to each side, at most pushChokeRange each.
float WidthAt(const World &world, Vec3 point, Vec3 along, const PlanTuning &tuning) {
	Vec3 across = Normalize(Vec3{-along.y, along.x, 0.0f});
	float width = 0.0f;
	for (float side : {1.0f, -1.0f}) {
		Trace trace = world.TraceRay(point, point + across * (side * tuning.pushChokeRange), Mask::SolidBrushOnly);
		width += trace.fraction * tuning.pushChokeRange;
	}
	return width;
}

// The samples of a route every kChokeSampleUnits, away from its ends by
// kChokeEndShare of its length, their widths not measured yet.
std::vector<ChokeSample> SamplesAlong(const std::vector<Vec3> &corners) {
	std::vector<ChokeSample> samples;
	float length = FreeSpace::LengthOf(corners);
	float walked = 0.0f;
	for (size_t index = 1; index < corners.size(); index++) {
		Vec3 leg = corners[index] - corners[index - 1];
		float legLength = Length(leg);
		Vec3 along{leg.x, leg.y, 0.0f};
		if (legLength >= 1.0f && Length(along) >= 1.0f) {
			along = Normalize(along);
			for (float at = 0.0f; at < legLength; at += kChokeSampleUnits) {
				float share = (walked + at) / length;
				if (share < kChokeEndShare || share > 1.0f - kChokeEndShare) {
					continue;
				}
				samples.push_back({corners[index - 1] + leg * (at / legLength), along, 0.0f});
			}
		}
		walked += legLength;
	}
	return samples;
}

int StepTracesOf(const PlanInputs &inputs) {
	return inputs.traces != nullptr ? inputs.traces->StepTraces() : 0;
}

// Searches the route of the work's first task within the step's trace
// budget; true once the search is done (work.samples then holds the route's
// samples, none without a route). A search the budget cut short is searched
// again by a later step, which costs only the traces not made yet: the
// choke space keeps every cell and link it traced, the trace memo the
// shortening's traces, so the route found is the one an unbounded search
// finds. Should the memo forget those faster than the steps trace them, the
// search would never end: after kChokeSearchMaxTraces it ends as one
// without a route.
bool SearchChokeRoute(const PlanInputs &inputs, FreeSpace &space, const ChokeTask &task, ChokeWork &work,
                      const PlanTuning &tuning) {
	if (inputs.IsBudgetSpent()) {
		return false;
	}
	int tracesBefore = StepTracesOf(inputs);
	RouteBudget budget{inputs.traces};
	std::vector<Vec3> corners;
	bool found = space.Route(task.from, task.to, inputs.world, tuning.routeMaxCells, corners, &budget);
	work.searchTraces += StepTracesOf(inputs) - tracesBefore;
	bool cutShort = budget.IsSpent();
	if (cutShort && work.searchTraces <= kChokeSearchMaxTraces) {
		return false;
	}
	work.samples = found && !cutShort ? SamplesAlong(corners) : std::vector<ChokeSample>{};
	work.routed = true;
	return true;
}

// Measures the route of the work's first task, as far as the step's trace
// budget lets it: its search, then the passage's width at each sample.
// True once all is measured.
bool MeasureChokeRoute(const PlanInputs &inputs, FreeSpace &space, const ChokeTask &task, ChokeWork &work,
                       const PlanTuning &tuning) {
	if (!work.routed && !SearchChokeRoute(inputs, space, task, work, tuning)) {
		return false;
	}
	for (; work.measured < work.samples.size(); work.measured++) {
		if (inputs.IsBudgetSpent()) {
			return false;
		}
		ChokeSample &sample = work.samples[work.measured];
		sample.width = WidthAt(inputs.world, sample.point, sample.along, tuning);
	}
	return true;
}

// The chokes along a measured route: each narrowest sample of a stretch
// narrower than pushChokeMaxWidth, the narrowest within pushChokeSpacing.
void AddChokes(const std::vector<ChokeSample> &samples, const PlanTuning &tuning, std::vector<Choke> &chokes) {
	int window = std::max(1, static_cast<int>(tuning.pushChokeSpacing / kChokeSampleUnits));
	for (int index = 0; index < static_cast<int>(samples.size()); index++) {
		const ChokeSample &sample = samples[static_cast<size_t>(index)];
		if (sample.width >= tuning.pushChokeMaxWidth) {
			continue;
		}
		bool isNarrowest = true;
		for (int other = std::max(0, index - window);
		     other <= std::min(static_cast<int>(samples.size()) - 1, index + window) && isNarrowest; other++) {
			const ChokeSample &near = samples[static_cast<size_t>(other)];
			isNarrowest = other == index || near.width > sample.width || (near.width == sample.width && other > index);
		}
		bool isKnown = false;
		for (const Choke &choke : chokes) {
			isKnown = isKnown || Distance(choke.center, sample.point) < tuning.pushChokeSpacing;
		}
		if (isNarrowest && !isKnown) {
			chokes.push_back({sample.point, sample.along, sample.width});
		}
	}
}

// Where team stood after the first round start of the stores: the place of
// its player nearest the middle of its players kStartPlaceSeconds after
// the round start, when they have respawned; false without one.
bool TeamStartPlace(const PlanInputs &inputs, int team, Vec3 &place) {
	const Timeline &timeline = inputs.timeline;
	for (int index = 0; index < timeline.Length(); index++) {
		const Fact &fact = timeline.Get(index);
		if (fact.kind != FactKind::RoundStart) {
			continue;
		}
		int tick = fact.tick + inputs.Ticks(kStartPlaceSeconds);
		std::vector<Vec3> places;
		Vec3 sum;
		for (int client = 1; client <= kMaxPlayers; client++) {
			PlayerSample sample;
			if (inputs.snapshots.GetInterpolated(client, tick, sample) && sample.alive && sample.team == team) {
				places.push_back(sample.origin);
				sum = sum + sample.origin;
			}
		}
		if (places.empty()) {
			continue;
		}
		Vec3 middle = sum * (1.0f / static_cast<float>(places.size()));
		place = *std::min_element(places.begin(), places.end(), [middle](Vec3 a, Vec3 b) {
			return Distance(a, middle) < Distance(b, middle);
		});
		return true;
	}
	return false;
}

// The task of the route from from to to, at eye height.
ChokeTask RouteTask(Vec3 from, Vec3 to) {
	from.z += kEyeHeight;
	to.z += kEyeHeight;
	return ChokeTask{false, from, to, 0.0f};
}

// The control points' tasks: each point's area (going onto a point is
// going through too; open ground has no narrowing), then the route to the
// next point.
std::vector<ChokeTask> PointTasks(const PlanInputs &inputs) {
	std::vector<ChokeTask> tasks;
	for (int index = 0; index < inputs.objective.PointCount(); index++) {
		ControlPointState point, next;
		if (!inputs.objective.PointAt(index, 0, point)) {
			continue;
		}
		tasks.push_back(ChokeTask{true, point.position, point.position, inputs.captureRadius});
		if (inputs.objective.PointAt(index + 1, 0, next)) {
			tasks.push_back(RouteTask(point.position, next.position));
		}
	}
	return tasks;
}

// The single point's tasks: the routes from each team's side at the first
// round start to it; none while that is not known.
std::vector<ChokeTask> SideTasks(const PlanInputs &inputs) {
	ControlPointState only;
	Vec3 starts[2];
	if (inputs.objective.PointCount() != 1 || !inputs.objective.PointAt(0, 0, only) ||
	    !TeamStartPlace(inputs, kTeamRed, starts[0]) || !TeamStartPlace(inputs, kTeamBlue, starts[1])) {
		return {};
	}
	return {RouteTask(starts[0], only.position), RouteTask(starts[1], only.position)};
}

// Does the memo's queued tasks in order, as far as the step's trace budget
// lets it, adding their chokes; true once all are done.
bool DoChokeWork(const PlanInputs &inputs, ChokeMemo &memo, const PlanTuning &tuning) {
	ChokeWork &work = memo.work;
	for (; work.next < work.tasks.size(); work.next++) {
		const ChokeTask &task = work.tasks[work.next];
		if (task.isArea) {
			memo.chokes.push_back({task.from, Vec3{1.0f, 0.0f, 0.0f}, 0.0f, task.radius});
			continue;
		}
		if (!MeasureChokeRoute(inputs, *memo.space, task, work, tuning)) {
			return false;
		}
		AddChokes(work.samples, tuning, memo.chokes);
		work.routed = false;
		work.samples.clear();
		work.measured = 0;
		work.searchTraces = 0;
	}
	return true;
}

// Queues tasks unless some are queued, and does them; true once the queued
// ones are all done (false without any).
bool FinishChokeTasks(const PlanInputs &inputs, ChokeMemo &memo, std::vector<ChokeTask> (*tasksOf)(const PlanInputs &),
                      const PlanTuning &tuning) {
	if (memo.work.tasks.empty()) {
		memo.work.tasks = tasksOf(inputs);
	}
	if (memo.work.tasks.empty() || !DoChokeWork(inputs, memo, tuning)) {
		return false;
	}
	memo.work = ChokeWork{};
	return true;
}

// The map's chokes found so far: the control points' areas and the
// narrowings along the routes between neighbouring points, and with a
// single point those from each team's side at the first round start to it,
// once a round start is known. Their work goes on from where the last step
// left it, within the step's trace budget.
const std::vector<Choke> &MapChokes(const PlanInputs &inputs, const PlanTuning &tuning) {
	static const std::vector<Choke> kNone;
	if (inputs.chokes == nullptr) {
		return kNone;
	}
	ChokeMemo &memo = *inputs.chokes;
	if (!memo.space) {
		memo.space = std::make_unique<FreeSpace>(tuning.gridCell, tuning.pushChokeHull, tuning.gridCoarseFactor);
	}
	if (!memo.computed) {
		memo.computed = FinishChokeTasks(inputs, memo, PointTasks, tuning);
		if (!memo.computed) {
			return memo.chokes;
		}
	}
	if (!memo.sidesComputed) {
		memo.sidesComputed = FinishChokeTasks(inputs, memo, SideTasks, tuning);
	}
	return memo.chokes;
}

// The middle of the enemies of team alive at tick within radius of place;
// false without any.
bool EnemyMiddleNear(const PlanInputs &inputs, int team, int tick, Vec3 place, float radius, Vec3 &middle) {
	Vec3 sum;
	int count = 0;
	for (int client = 1; client <= kMaxPlayers; client++) {
		PlayerSample sample;
		if (inputs.snapshots.GetInterpolated(client, tick, sample) && sample.alive && sample.team >= kTeamRed &&
		    sample.team != team && Distance(sample.origin, place) <= radius) {
			sum = sum + sample.origin;
			count++;
		}
	}
	middle = count > 0 ? sum * (1.0f / static_cast<float>(count)) : Vec3{};
	return count > 0;
}

// The middle of all the enemies of team alive at tick; false without any.
bool EnemyMiddle(const PlanInputs &inputs, int team, int tick, Vec3 &middle) {
	return EnemyMiddleNear(inputs, team, tick, Vec3{}, std::numeric_limits<float>::infinity(), middle);
}

// The choke as crossed towards the enemies of team at tick: its direction
// turned to point at their middle (a point's area is entered from anywhere).
Choke TowardsEnemies(const PlanInputs &inputs, const Choke &choke, int team, int tick) {
	Choke towards = choke;
	Vec3 enemies;
	if (EnemyMiddle(inputs, team, tick, enemies) && Dot(enemies - choke.center, choke.along) < 0.0f) {
		towards.along = choke.along * -1.0f;
	}
	return towards;
}

// How far client is past the choke at tick (negative: before it): past its
// middle's plane, or inside a point's area by its edge; false while they are
// not alive then.
bool PastChoke(const PlanInputs &inputs, int client, const Choke &choke, int tick, float &past) {
	PlayerSample sample;
	if (!inputs.snapshots.GetInterpolated(client, tick, sample) || !sample.alive) {
		return false;
	}
	past = choke.radius > 0.0f ? choke.radius - Distance(sample.origin, choke.center)
	                           : Dot(sample.origin - choke.center, choke.along);
	return true;
}

// True if client moves through the plane at crossing: pushThroughDistance
// before it within pushApproachSeconds before, and as far past it within
// pushTeammateSeconds after.
bool MovesThrough(const PlanInputs &inputs, int client, const Choke &choke, int crossing, const PlanTuning &tuning) {
	int step = std::max(1, inputs.Ticks(kPushStepSeconds));
	bool cameFrom = false, wentOn = false;
	for (int tick = crossing - inputs.Ticks(tuning.pushApproachSeconds);
	     tick <= crossing + inputs.Ticks(tuning.pushTeammateSeconds); tick += step) {
		float past;
		if (!PastChoke(inputs, client, choke, tick, past)) {
			continue;
		}
		cameFrom = cameFrom || (tick < crossing && past <= -tuning.pushThroughDistance);
		wentOn = wentOn || (tick > crossing && past >= tuning.pushThroughDistance);
	}
	return cameFrom && wentOn;
}

// The first tick after outsideTick, up to insideTick, at which client is
// on the side of the choke he is on at insideTick: a side change between
// the two narrowed down to its exact tick.
int ExactCrossing(const PlanInputs &inputs, int client, const Choke &choke, int outsideTick, int insideTick) {
	float inside;
	if (!PastChoke(inputs, client, choke, insideTick, inside)) {
		return insideTick;
	}
	int before = outsideTick;
	int after = insideTick;
	while (after - before > 1) {
		int middle = before + (after - before) / 2;
		float past;
		bool isInside = PastChoke(inputs, client, choke, middle, past) && (past < 0.0f) == (inside < 0.0f);
		(isInside ? after : before) = middle;
	}
	return after;
}

// The tick in [fromTick, toTick] at which client, of team, goes through the
// choke towards the enemies (crossing a point's area's edge inwards, or a
// narrowing's middle plane within pushChokeReach of it in the direction of
// the enemies' middle then, moving through it), 0 if they do not; crossed
// receives the choke as crossed. The side is looked at every
// kPushStepSeconds and a change narrowed down to its exact tick, so the
// crossing does not depend on where the window starts.
int PassageTick(const PlanInputs &inputs, int client, int team, const Choke &choke, int fromTick, int toTick,
                const PlanTuning &tuning, Choke &crossed) {
	int step = std::max(1, inputs.Ticks(kPushStepSeconds));
	float before = 0.0f;
	bool hasBefore = false;
	for (int tick = fromTick - step, last = fromTick - step; tick <= toTick; last = tick, tick += step) {
		float past;
		if (!PastChoke(inputs, client, choke, tick, past)) {
			hasBefore = false;
			continue;
		}
		bool changed = hasBefore && (before < 0.0f) != (past < 0.0f);
		before = past;
		hasBefore = true;
		if (!changed) {
			continue;
		}
		int crossing = ExactCrossing(inputs, client, choke, last, tick);
		PlayerSample sample;
		if (crossing < fromTick || crossing > toTick || !inputs.snapshots.GetInterpolated(client, crossing, sample) ||
		    (choke.radius == 0.0f && Distance(sample.origin, choke.center) > tuning.pushChokeReach)) {
			continue;
		}
		Choke towards = choke.radius > 0.0f ? choke : TowardsEnemies(inputs, choke, team, crossing);
		float now, earlier;
		if (PastChoke(inputs, client, towards, crossing, now) &&
		    PastChoke(inputs, client, towards, crossing - 1, earlier) && earlier < 0.0f && now >= 0.0f &&
		    MovesThrough(inputs, client, towards, crossing, tuning)) {
			crossed = towards;
			return crossing;
		}
	}
	return 0;
}

// True if client keeps going at the enemies near the choke at place (within
// pushRadius, so a respawn far away does not move them):
// pushKeepGoingSeconds after tick pushThroughDistance nearer their middle
// than at tick (their middle at tick once none is near).
bool KeepsGoing(const PlanInputs &inputs, int client, int tick, Vec3 place, const PlanTuning &tuning) {
	int later = tick + inputs.Ticks(tuning.pushKeepGoingSeconds);
	PlayerSample now, then;
	Vec3 enemiesNow, enemiesThen;
	if (!inputs.snapshots.GetInterpolated(client, tick, now) || !now.alive ||
	    !inputs.snapshots.GetInterpolated(client, later, then) || !then.alive ||
	    !EnemyMiddleNear(inputs, now.team, tick, place, tuning.pushRadius, enemiesNow)) {
		return false;
	}
	if (!EnemyMiddleNear(inputs, now.team, later, place, tuning.pushRadius, enemiesThen)) {
		enemiesThen = enemiesNow;
	}
	return Distance(now.origin, enemiesNow) - Distance(then.origin, enemiesThen) >= tuning.pushThroughDistance;
}

// How many of the medic's teammates go through the choke within
// pushTeammateSeconds of his passage and keep going at the enemies.
int TeammatesThrough(const PlanInputs &inputs, int team, int medic, const Choke &choke, int passage,
                     const PlanTuning &tuning) {
	int window = inputs.Ticks(tuning.pushTeammateSeconds);
	int through = 0;
	for (int client = 1; client <= kMaxPlayers; client++) {
		PlayerSample sample;
		if (client == medic || !inputs.snapshots.GetInterpolated(client, passage, sample) || sample.team != team) {
			continue;
		}
		Choke crossed;
		int own = PassageTick(inputs, client, team, choke, passage - window, passage + window, tuning, crossed);
		through += own != 0 && KeepsGoing(inputs, client, own, choke.center, tuning) ? 1 : 0;
	}
	return through;
}

// True if a kill or damage between the two teams comes within
// pushFightSeconds after tick.
bool FightFollows(const PlanInputs &inputs, int tick, const PlanTuning &tuning) {
	const Timeline &timeline = inputs.timeline;
	int until = tick + inputs.Ticks(tuning.pushFightSeconds);
	for (int index = timeline.FirstIndexAtOrAfter(tick); index < timeline.Length(); index++) {
		const Fact &fact = timeline.Get(index);
		if (fact.tick > until) {
			break;
		}
		if (fact.kind != FactKind::Kill && fact.kind != FactKind::Damage) {
			continue;
		}
		PlayerSample actor, affected;
		if (inputs.snapshots.GetAt(fact.actor, fact.tick, actor) &&
		    inputs.snapshots.GetAt(fact.affected, fact.tick, affected) && actor.team >= kTeamRed &&
		    affected.team >= kTeamRed && actor.team != affected.team) {
			return true;
		}
	}
	return false;
}

// True if an alive enemy of team is within pushEnemyNear of place at tick.
bool EnemyNear(const PlanInputs &inputs, int team, Vec3 place, int tick, const PlanTuning &tuning) {
	for (int client = 1; client <= kMaxPlayers; client++) {
		PlayerSample sample;
		if (inputs.snapshots.GetInterpolated(client, tick, sample) && sample.alive && sample.team >= kTeamRed &&
		    sample.team != team && Distance(sample.origin, place) <= tuning.pushEnemyNear) {
			return true;
		}
	}
	return false;
}

void FindEnd(const PlanInputs &inputs, PushPlan &plan, const PlanTuning &tuning) {
	// A push that starts with an uber is shown after the uber's own shot:
	// its longest shot counts from there.
	float uberShotSeconds = plan.byUber ? kUberSeconds : 0.0f;
	int longest = plan.startTick + inputs.Ticks(uberShotSeconds + tuning.pushMaxSeconds);
	int until = std::min(longest, inputs.lookaheadTick);
	plan.endTick = longest;
	plan.end = PushEnd::Longest;

	const Timeline &timeline = inputs.timeline;
	for (int index = timeline.FirstIndexAtOrAfter(plan.startTick); index < timeline.Length(); index++) {
		const Fact &fact = timeline.Get(index);
		if (fact.tick > until) {
			break;
		}
		// A capture after the passage, of the point the push goes onto.
		bool isAfterPassage = fact.tick > plan.startTick + inputs.Ticks(tuning.pushBeforeSeconds);
		if (fact.kind == FactKind::Captured && fact.team == plan.team && isAfterPassage &&
		    (plan.point == kNoPoint || fact.point == plan.point)) {
			plan.endTick = fact.tick;
			plan.end = PushEnd::Capture;
			until = fact.tick;
			break;
		}
	}

	// Turned back: the team's middle that much further from the middle of
	// the enemies near the push (within pushRadius of its place) than its
	// nearest.
	float nearest = -1.0f;
	Vec3 enemies;
	bool hasEnemies = false;
	int step = std::max(1, inputs.Ticks(kPushStepSeconds));
	int opponents = plan.team == kTeamRed ? kTeamBlue : kTeamRed;
	for (int tick = plan.startTick; tick <= until; tick += step) {
		if (TeamAlive(inputs.snapshots, plan.team, tick) <= tuning.pushWipePlayers ||
		    TeamAlive(inputs.snapshots, opponents, tick) <= tuning.pushWipePlayers) {
			plan.endTick = tick;
			plan.end = PushEnd::Wipe;
			return;
		}
		Vec3 centroid;
		if (TeamCentroid(inputs.snapshots, plan.team, tick, plan.place, 2.0f * tuning.pushRadius, centroid) == 0) {
			continue;
		}
		// The enemies near the push; with none near, where they were last.
		Vec3 nearEnemies;
		if (EnemyMiddleNear(inputs, plan.team, tick, plan.place, tuning.pushRadius, nearEnemies)) {
			enemies = nearEnemies;
			hasEnemies = true;
		}
		if (!hasEnemies) {
			continue;
		}
		float distance = Distance(centroid, enemies);
		nearest = nearest < 0.0f ? distance : std::min(nearest, distance);
		if (distance > nearest + tuning.pushTurnBackDistance) {
			plan.endTick = tick;
			plan.end = PushEnd::TurnedBack;
			return;
		}
	}
}

// Where a camera wanted around the fight's center can stand: the wanted
// spot, or pulled in towards the center as far as the walls let the box
// come, when that keeps worldMinReach of the way (as KeepTargetsClear pulls a
// target in). A center too near the world for the box needs the wanted spot
// to have a view of it (HasWorldView). Returns false without a place.
bool SpotInReach(const World &world, Vec3 center, Vec3 wanted, const PlanTuning &tuning, Vec3 &spot) {
	if (!RigBoxFits(world, center, tuning.hull)) {
		spot = wanted;
		return HasWorldView(world, wanted, center, tuning);
	}
	Vec3 clear;
	if (RigClearPathWithHull(world, center, wanted, tuning.hull, clear)) {
		spot = wanted;
		return true;
	}
	if (RigShareOfPath(center, wanted, clear) < tuning.worldMinReach) {
		return false;
	}
	spot = clear - Normalize(wanted - center) * 1.0f;
	return true;
}

// The spot of the push's second part: around the fight's middle at
// fromTick, the one that sees the most players of both teams until the end,
// with room and a short flight from where the camera is then, an open view
// first. Once the step's trace budget is spent, the best of those judged.
Vec3 ChoosePushSpot(const PlanInputs &inputs, const PlannedScene &scene, int fromTick, Vec3 camera,
                    const PlanTuning &tuning) {
	Vec3 center = FightCenter(inputs, scene, fromTick, tuning);
	int judgeStep = std::max(1, inputs.Ticks(tuning.spotJudgeStepSeconds));
	int judgeUntil = std::min(scene.endTick, inputs.lookaheadTick);
	float flightLimit = tuning.pushMaxFlight;
	float startYaw = std::atan2(camera.y - center.y, camera.x - center.x);

	SpotChoice<Vec3> chosen;
	for (float pitchShare : kSpotPitchShares) {
		float pitch = tuning.pushOverviewPitch * pitchShare;
		for (float distanceShare : kSpotDistanceShares) {
			float distance = tuning.pushOverviewDistance * distanceShare;
			// With the step's trace budget spent, the best of the spots judged.
			for (int turn = 0; turn < kSpotYaws && !inputs.IsBudgetSpent(); turn++) {
				float yaw = RadToDeg(startYaw) + 360.0f * static_cast<float>(turn) / static_cast<float>(kSpotYaws);
				Vec3 spot;
				if (!SpotInReach(inputs.world, center, RigOrbitPoint(center, yaw, pitch, distance), tuning, spot)) {
					continue;
				}
				float flight = Distance(spot, camera);
				if (flight > flightLimit) {
					continue;
				}
				float score = RoomAroundCamera(spot, inputs.world, tuning.spotRoomDistance) * tuning.spotScoreRoom -
				              flight / 100.0f * tuning.spotScorePerFlight100;
				for (int tick = fromTick; tick <= judgeUntil; tick += judgeStep) {
					for (int client = 1; client <= kMaxPlayers; client++) {
						PlayerSample sample;
						if (!inputs.snapshots.GetInterpolated(client, tick, sample) || !sample.alive ||
						    sample.team < kTeamRed || Distance(sample.origin, scene.place) > tuning.pushRadius) {
							continue;
						}
						Vec3 chest = sample.origin;
						chest.z += kChestHeight;
						// The medic the push is about counts as much as kMedicWeight players.
						float weight = client == scene.subject ? kMedicWeight : 1.0f;
						score += Sees(inputs.world, spot, chest) ? weight * tuning.spotScorePerSubject / 2.0f : 0.0f;
					}
				}
				if (!chosen.CanTake(score)) {
					continue;
				}
				chosen.Offer(spot, score, IsViewOpen(spot, {center}, inputs.world, tuning));
			}
		}
	}
	return chosen.Found() ? chosen.Best() : camera;
}

// Low behind the medic at tick along his movement (towards the point while
// he stands): pushBack behind and pushUp above his eyes; eye receives his
// eyes and ahead the direction he moves in.
Vec3 BehindMedic(const PlanInputs &inputs, const PlannedScene &scene, int tick, const PlanTuning &tuning, Vec3 &eye,
                 Vec3 &ahead) {
	PlayerSample medic, before;
	bool hasMedic = inputs.snapshots.GetInterpolated(scene.subject, tick, medic) && medic.alive;
	Vec3 centroid;
	TeamCentroid(inputs.snapshots, scene.team, tick, scene.place, tuning.pushRadius, centroid);
	eye = hasMedic ? medic.origin : centroid;
	eye.z += kEyeHeight;
	ahead = scene.place - eye;
	if (hasMedic && inputs.snapshots.GetInterpolated(scene.subject, tick - inputs.Ticks(kMovementSeconds), before) &&
	    Distance(before.origin, medic.origin) > 20.0f) {
		ahead = medic.origin - before.origin;
	}
	ahead.z = 0.0f;
	ahead = Length(ahead) > 1.0f ? Normalize(ahead) : Vec3{1.0f, 0.0f, 0.0f};
	Vec3 behind = eye - ahead * tuning.pushBack;
	behind.z += tuning.pushUp;
	return behind;
}

}  // namespace

PlannedScene PushPlan::Scene() const {
	PlannedScene scene;
	scene.type = PlannedRigType::Push;
	scene.subject = medic;
	scene.team = team;
	scene.point = point;
	scene.place = place;
	scene.startTick = startTick;
	scene.endTick = endTick;
	scene.key = int64_t{startTick} * kPushKeyPerTick + team;
	return scene;
}

bool FindPush(const PlanInputs &inputs, int team, int fromTick, int toTick, const PlanTuning &tuning,
              PushPlan &plan) {
	const std::vector<Choke> &chokes = MapChokes(inputs, tuning);
	int ahead = inputs.Ticks(std::max({tuning.pushTeammateSeconds, tuning.pushKeepGoingSeconds, tuning.pushFightSeconds}));
	int until = std::min(toTick, inputs.lookaheadTick - ahead);
	if (chokes.empty() || until < fromTick) {
		return false;
	}
	// The earliest passage of any medic of the team through any choke.
	int best = 0;
	for (int medic = 1; medic <= kMaxPlayers; medic++) {
		PlayerSample sample;
		if (!inputs.snapshots.GetInterpolated(medic, fromTick, sample) || sample.team != team ||
		    sample.playerClass != kClassMedic) {
			continue;
		}
		for (const Choke &choke : chokes) {
			// Every passage of the medic through this choke in turn, until one
			// is a push or one comes later than the earliest push found.
			Choke towards;
			for (int passage = PassageTick(inputs, medic, team, choke, fromTick, until, tuning, towards);
			     passage != 0 && (best == 0 || passage < best);
			     passage = PassageTick(inputs, medic, team, choke, passage + 1, until, tuning, towards)) {
				PlayerSample at;
				if (!inputs.snapshots.GetInterpolated(medic, passage, at) ||
				    !EnemyNear(inputs, team, at.origin, passage, tuning) ||
				    !KeepsGoing(inputs, medic, passage, towards.center, tuning) ||
				    TeammatesThrough(inputs, team, medic, towards, passage, tuning) < tuning.pushTeammatesThrough ||
				    !FightFollows(inputs, passage, tuning)) {
					continue;
				}
				ObjectiveSample objective;
				plan = PushPlan{};
				plan.team = team;
				plan.medic = medic;
				plan.point = inputs.objective.GetAt(passage, objective) ? objective.contestedPoint : kNoPoint;
				plan.place = towards.center;
				plan.startTick = std::max(0, passage - inputs.Ticks(tuning.pushBeforeSeconds));
				best = passage;
				break;
			}
		}
	}
	if (best == 0) {
		return false;
	}
	FindEnd(inputs, plan, tuning);
	return plan.endTick > plan.startTick;
}

bool FindPushOfUber(const PlanInputs &inputs, int team, int medic, int uberTick, const PlanTuning &tuning,
                    PushPlan &plan) {
	int from = uberTick;
	int until = uberTick + inputs.Ticks(kUberSeconds);
	while (from <= until && FindPush(inputs, team, from, until, tuning, plan)) {
		if (plan.medic == medic) {
			plan.byUber = true;
			FindEnd(inputs, plan, tuning);
			return plan.endTick > plan.startTick;
		}
		from = plan.startTick + inputs.Ticks(tuning.pushBeforeSeconds) + 1;
	}
	return false;
}

std::vector<PlanTarget> PushTargets(const PlanInputs &inputs, const PlannedScene &scene, SceneMemory &memory,
                                    int fromTick, int toTick, const PlanTuning &tuning) {
	if (memory.shotStartTick == 0) {
		memory.shotStartTick = inputs.broadcastTick;
	}
	int overviewTick = memory.shotStartTick + inputs.Ticks(tuning.pushFlyoverSeconds);
	int count = (toTick - fromTick) / tuning.poseTicks + 1;
	std::vector<PlanTarget> targets(static_cast<size_t>(count));
	for (int index = 0; index < count; index++) {
		int tick = fromTick + index * tuning.poseTicks;
		int readTick = std::min(tick, inputs.lookaheadTick);
		PlanTarget &target = targets[static_cast<size_t>(index)];
		target.valid = true;
		// Both teams' players around the push: what the camera keeps in view.
		Vec3 center = FightCenter(inputs, scene, readTick, tuning);
		target.look = center;
		target.anchor = center;
		if (tick < overviewTick) {
			// From low behind the medic forward through the pushing players at
			// that height, turning from ahead of him towards both teams.
			Vec3 eye, ahead;
			Vec3 behind = BehindMedic(inputs, scene, readTick, tuning, eye, ahead);
			Vec3 through;
			TeamCentroid(inputs.snapshots, scene.team, readTick, scene.place, tuning.pushRadius, through);
			through.z = behind.z;
			float share = std::clamp(static_cast<float>(tick - memory.shotStartTick) /
			                             static_cast<float>(std::max(1, overviewTick - memory.shotStartTick)),
			                         0.0f, 1.0f);
			target.origin = behind + (through - behind) * share;
			Vec3 lookAhead = eye + ahead * tuning.pushLookAhead;
			target.look = lookAhead + (center - lookAhead) * share;
			target.anchor = target.look;
			continue;
		}
		if (!memory.hasSpot) {
			int at = std::min(overviewTick, inputs.lookaheadTick);
			Vec3 eye, ahead;
			Vec3 camera = BehindMedic(inputs, scene, at, tuning, eye, ahead);
			memory.hasSpot = true;
			memory.spotTick = overviewTick;
			memory.spot = ChoosePushSpot(inputs, scene, at, camera, tuning);
			memory.spotCenter = FightCenter(inputs, scene, at, tuning);
		}
		target.origin = memory.spot + (center - memory.spotCenter) * tuning.pushDriftShare;
	}
	return targets;
}

}  // namespace director
