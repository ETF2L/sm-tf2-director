// Copyright 2026 ETF2L Contributors, Dave
//
// The tick-stamped stores: binary searches, interpolation and pruning.
#include <cmath>
#include <limits>
#include <stdexcept>

#include "director/candidates.h"
#include "director/objective.h"
#include "director/rig_math.h"
#include "director/rigs.h"
#include "director/snapshots.h"
#include "director/timeline.h"
#include "test.h"

using namespace director;

namespace {

Fact FactAt(int tick) {
	Fact fact;
	fact.Set(tick, FactKind::Kill, 1, 2, 0, kNoPoint, kTeamRed);
	return fact;
}

PlayerSample SampleAt(int tick, Vec3 origin, float yaw, bool alive = true) {
	PlayerSample sample;
	sample.tick = tick;
	sample.origin = origin;
	sample.angles[0] = 10.0f;
	sample.angles[1] = yaw;
	sample.alive = alive;
	sample.team = kTeamBlue;
	sample.playerClass = kClassMedic;
	return sample;
}

}  // namespace

TEST(TimelineFindsAndPrunes) {
	Timeline timeline;
	for (int tick : {10, 20, 20, 30}) {
		timeline.Add(FactAt(tick));
	}
	CHECK(timeline.FirstIndexAtOrAfter(5) == 0);
	CHECK(timeline.FirstIndexAtOrAfter(20) == 1);
	CHECK(timeline.FirstIndexAtOrAfter(21) == 3);
	CHECK(timeline.FirstIndexAtOrAfter(31) == 4);

	timeline.Prune(20);
	REQUIRE(timeline.Length() == 3);
	CHECK(timeline.Get(0).tick == 20);
}

TEST(FactKindNamesRoundTrip) {
	for (int index = 0; index <= static_cast<int>(FactKind::Jump); index++) {
		FactKind kind = FactKind::Kill;
		CHECK(FactKindFromName(FactKindName(static_cast<FactKind>(index)), kind));
		CHECK(static_cast<int>(kind) == index);
	}
	FactKind kind = FactKind::Damage;
	CHECK(!FactKindFromName("explosion", kind));
	CHECK(kind == FactKind::Damage);
}

TEST(SnapshotsLookUpTheSampleAtOrBefore) {
	Snapshots snapshots;
	CHECK(!snapshots.Add(0, SampleAt(1, {}, 0.0f)));
	CHECK(!snapshots.Add(kMaxPlayers + 1, SampleAt(1, {}, 0.0f)));
	snapshots.Add(3, SampleAt(100, {0, 0, 0}, 0.0f));
	snapshots.Add(3, SampleAt(200, {100, 0, 0}, 0.0f));

	PlayerSample sample;
	CHECK(!snapshots.GetAt(3, 99, sample));
	REQUIRE(snapshots.GetAt(3, 199, sample));
	CHECK(sample.tick == 100);
	REQUIRE(snapshots.GetAt(3, 200, sample));
	CHECK(sample.tick == 200);
	REQUIRE(snapshots.GetLatest(3, sample));
	CHECK(sample.tick == 200);
	CHECK(!snapshots.GetLatest(4, sample));

	CHECK(IsKnownAt(snapshots, 3, 150));
	CHECK(!IsKnownAt(snapshots, 3, 50));
	CHECK(IsMedicAt(snapshots, 3, 150));
	CHECK(IsAliveAt(snapshots, 3, 150));
	CHECK(!IsKnownAt(snapshots, 0, 150));
}

TEST(SnapshotsInterpolateAcrossTheYawWrap) {
	Snapshots snapshots;
	snapshots.Add(1, SampleAt(100, {0, 0, 0}, 170.0f));
	snapshots.Add(1, SampleAt(200, {100, -50, 20}, -170.0f));

	PlayerSample sample;
	REQUIRE(snapshots.GetInterpolated(1, 150, sample));
	CHECK(sample.tick == 100);
	CHECK(sample.origin == (Vec3{50, -25, 10}));
	CHECK(sample.angles[1] == 180.0f);
	CHECK(sample.angles[0] == 10.0f);

	REQUIRE(snapshots.GetInterpolated(1, 250, sample));
	CHECK(sample.origin == (Vec3{100, -50, 20}));
	CHECK(!snapshots.GetInterpolated(1, 99, sample));

	CHECK(WrappedDifference(-170.0f, 170.0f) == 20.0f);
	CHECK(WrappedDifference(170.0f, -170.0f) == -20.0f);
	CHECK(WrappedDifference(900.0f, 0.0f) == 180.0f);
}

TEST(SnapshotsKeepTheEarlierPositionAcrossADeath) {
	Snapshots snapshots;
	snapshots.Add(2, SampleAt(100, {0, 0, 0}, 0.0f));
	snapshots.Add(2, SampleAt(200, {500, 0, 0}, 90.0f, false));
	snapshots.Add(2, SampleAt(300, {500, 0, 0}, 90.0f, false));

	PlayerSample sample;
	REQUIRE(snapshots.GetInterpolated(2, 150, sample));
	CHECK(sample.origin == (Vec3{0, 0, 0}));
	CHECK(sample.angles[1] == 0.0f);

	CHECK(snapshots.FirstDeathBetween(2, 100, 300) == 200);
	CHECK(snapshots.FirstDeathBetween(2, 100, 199) == 0);
	CHECK(snapshots.FirstDeathBetween(2, 200, 300) == 0);
}

TEST(SnapshotsPruneKeepsTheSampleBeforeTheTick) {
	Snapshots snapshots;
	for (int tick : {10, 20, 30}) {
		snapshots.Add(kMaxPlayers, SampleAt(tick, {}, 0.0f));
	}
	snapshots.Prune(20);
	CHECK(snapshots.Length(kMaxPlayers) == 3);
	snapshots.Prune(25);
	REQUIRE(snapshots.Length(kMaxPlayers) == 2);
	PlayerSample sample;
	REQUIRE(snapshots.GetAt(kMaxPlayers, 25, sample));
	CHECK(sample.tick == 20);
}

TEST(RigStoreTellsSteadyStretches) {
	Rigs rigs;
	RigState &state = rigs.State(5);
	state.running = true;
	state.usable = true;
	const float tickInterval = 0.015f;
	CHECK(SecondsToRigTicks(kRigSampleSeconds, tickInterval) == 34);

	CHECK(rigs.SampleIfDue(100, tickInterval));
	CHECK(!rigs.SampleIfDue(133, tickInterval));
	state.jumped = true;
	state.jumpCause = RigJump::NewScene;
	CHECK(rigs.SampleIfDue(134, tickInterval));
	CHECK(!state.jumped);
	CHECK(state.jumpCause == RigJump::None);
	CHECK(rigs.SampleIfDue(168, tickInterval));

	RigSample sample;
	REQUIRE(rigs.GetAt(5, 150, sample));
	CHECK(sample.tick == 134);
	CHECK(sample.jumped);
	CHECK(sample.point == kNoPoint);
	CHECK(!rigs.GetAt(4, 150, sample));
	CHECK(!rigs.GetAt(kRigCount, 150, sample));

	CHECK(rigs.IsSteadyBetween(5, 100, 133));
	CHECK(!rigs.IsSteadyBetween(5, 100, 134));
	CHECK(rigs.IsSteadyBetween(5, 134, 200));
	CHECK(rigs.SteadyUntil(5, 100, 300) == 134);
	CHECK(rigs.SteadyUntil(5, 134, 300) == 300);
	CHECK(rigs.SteadyUntil(5, 99, 300) == 0);

	rigs.Prune(150);
	CHECK(rigs.SampleCount(5) == 2);
	rigs.Clear();
	CHECK(rigs.SampleCount(5) == 0);
	CHECK(!rigs.State(5).running);
	CHECK(rigs.State(5).usable);
	CHECK(rigs.LastSampleTick() == 0);
	CHECK(!rigs.HasSampled());

	// A sample at tick 0 is one like any other: the next is due a rig
	// sample interval later.
	CHECK(rigs.SampleIfDue(0, 0.015f));
	CHECK(rigs.HasSampled());
	CHECK(!rigs.SampleIfDue(1, 0.015f));
}

TEST(RecordedSubjectStandsOnTheSamples) {
	Snapshots snapshots;
	snapshots.Add(7, SampleAt(100, {0, 0, 0}, 0.0f));
	snapshots.Add(7, SampleAt(200, {100, 0, 0}, 20.0f));
	RigSubject subject = ReadRecordedSubject(snapshots, 7, 150);
	CHECK(subject.present);
	CHECK(subject.eye == (Vec3{50, 0, 68}));
	CHECK(subject.angles[1] == 10.0f);

	PlayerSample spectator = SampleAt(100, {}, 0.0f);
	spectator.team = kTeamSpectator;
	snapshots.Add(8, spectator);
	CHECK(!ReadRecordedSubject(snapshots, 8, 150).present);
	CHECK(!ReadRecordedSubject(snapshots, 9, 150).present);
}

TEST(TickHelpersRoundLikeSourcePawn) {
	const float tickInterval = 0.015f;
	CHECK(SecondsToTicks(0.25f, tickInterval) == 17);
	CHECK(SecondsToTicks(2.0f, tickInterval) == 134);
	CHECK(SecondsToTicks(0.0f, tickInterval) == 0);
	CHECK(IsStale(100, 267, 2.5f, tickInterval));
	CHECK(!IsStale(100, 266, 2.5f, tickInterval));
	CHECK(IsTooLate(100, 67, 0.5f, tickInterval));
	CHECK(!IsTooLate(100, 66, 0.5f, tickInterval));
	CHECK(TicksToSecondsAhead(90, 100, tickInterval) == 0.0f);
	CHECK(TicksToSecondsAhead(253, 100, tickInterval) == 153.0f * tickInterval);

	CHECK(RoundToNearest(2.5f) == 2);
	CHECK(RoundToNearest(3.5f) == 4);
	CHECK(RoundToNearest(-2.5f) == -2);
	CHECK(RoundToFloor(-0.5f) == -1);
	CHECK(RoundToCeil(-0.5f) == 0);
	CHECK(RoundToZero(-1.7f) == -1);
	CHECK(RoundToCeil(3.0e9f) == kPawnIntOverflow);
}

TEST(AnglesBeyondTheLoopsWrapAndNonFiniteOnesAreZero) {
	const float infinity = std::numeric_limits<float>::infinity();
	// Within ten turns the loops run as in the plugin.
	CHECK(WrappedDifference(3600.0f + 90.0f, 0.0f) == 90.0f);
	CHECK(WrappedDifference(-3600.0f - 90.0f, 0.0f) == -90.0f);
	// Beyond, std::remainder: a float minus 360 is the float itself from 2^33.
	float far = WrappedDifference(1.0e20f, 0.0f);
	CHECK(far >= -180.0f && far <= 180.0f);
	CHECK(WrappedDifference(36000.0f + 45.0f, 0.0f) == 45.0f);
	CHECK(WrappedDifference(infinity, 0.0f) == 0.0f);
	CHECK(WrappedDifference(0.0f, -infinity) == 0.0f);
	CHECK(WrappedDifference(std::nanf(""), 0.0f) == 0.0f);
	CHECK(RigAngleDifference(1.0e20f, 0.0f) == far);
	CHECK(RigAngleDifference(infinity, 10.0f) == 0.0f);

	Snapshots snapshots;
	snapshots.Add(1, SampleAt(100, {0, 0, 0}, 0.0f));
	snapshots.Add(1, SampleAt(200, {0, 0, 0}, 1.0e20f));
	snapshots.Add(1, SampleAt(300, {0, 0, 0}, infinity));
	PlayerSample sample;
	REQUIRE(snapshots.GetInterpolated(1, 150, sample));
	CHECK(std::isfinite(sample.angles[1]));
	REQUIRE(snapshots.GetInterpolated(1, 250, sample));
	CHECK(sample.angles[1] == 1.0e20f);  // no turn added: inf - 1e20 is no finite difference

	float value = 0.0f, rate = 0.0f;
	RigSpringAngle(value, rate, 1.0e20f, 5.0f, 0.06f);
	CHECK(std::isfinite(value));
}

TEST(StoresKeepTickOrderForLateAdds) {
	Timeline timeline;
	for (int tick : {10, 30, 20}) {
		timeline.Add(FactAt(tick));
	}
	Fact late = FactAt(20);
	late.actor = 7;
	timeline.Add(late);
	REQUIRE(timeline.Length() == 4);
	CHECK(timeline.Get(1).tick == 20);
	CHECK(timeline.Get(1).actor == 1);  // equal ticks keep their arrival order
	CHECK(timeline.Get(2).actor == 7);
	CHECK(timeline.Get(3).tick == 30);
	bool threw = false;
	try {
		timeline.Get(4);
	} catch (const std::logic_error &) {
		threw = true;
	}
	CHECK(threw);

	Snapshots snapshots;
	snapshots.Add(2, SampleAt(200, {200, 0, 0}, 0.0f));
	snapshots.Add(2, SampleAt(100, {100, 0, 0}, 0.0f));
	PlayerSample sample;
	REQUIRE(snapshots.GetAt(2, 150, sample));
	CHECK(sample.tick == 100);
	REQUIRE(snapshots.GetLatest(2, sample));
	CHECK(sample.tick == 200);

	MapInfo map;
	Objective objective(map);
	ObjectiveSample objectiveSample;
	objectiveSample.tick = 300;
	objectiveSample.contestedPoint = 1;
	objective.AddSample(objectiveSample);
	objectiveSample.tick = 100;
	objectiveSample.contestedPoint = 2;
	objective.AddSample(objectiveSample);
	CHECK(objective.ContestedPointAt(200) == 2);
	CHECK(objective.ContestedPointAt(300) == 1);

	Rigs rigs;
	rigs.State(kRigWide).running = true;
	rigs.Record(kRigWide, 200);
	rigs.Record(kRigWide, 100);
	RigSample rigSample;
	REQUIRE(rigs.GetAt(kRigWide, 150, rigSample));
	CHECK(rigSample.tick == 100);
	threw = false;
	try {
		rigs.Record(kRigCount, 100);
	} catch (const std::logic_error &) {
		threw = true;
	}
	CHECK(threw);

	map.points.push_back(ControlPoint{});
	map.points.push_back(ControlPoint{});  // index 0 twice
	threw = false;
	try {
		Objective twice(map);
	} catch (const std::logic_error &) {
		threw = true;
	}
	CHECK(threw);
}

TEST(LookSteadyUntilEndsAtANewLookAGapOrAnotherPoint) {
	Rigs rigs;
	RigState &state = rigs.State(kRigPoint);
	state.running = true;
	state.point = 2;
	for (int tick : {100, 134, 168, 202}) {
		rigs.Record(kRigPoint, tick);
	}
	// A blocked view keeps the look; usable is not asked.
	state.jumped = true;
	state.jumpCause = RigJump::Blocked;
	rigs.Record(kRigPoint, 236);
	CHECK(rigs.LookSteadyUntil(kRigPoint, 100, 270, kNoPoint) == 270);
	CHECK(rigs.LookSteadyUntil(kRigPoint, 100, 270, 2) == 270);
	CHECK(rigs.LookSteadyUntil(kRigPoint, 100, 270, 3) == 0);
	CHECK(rigs.LookSteadyUntil(kRigPoint, 99, 270, kNoPoint) == 0);
	// No samples for more than two sample intervals past the last: stopped there.
	CHECK(rigs.LookSteadyUntil(kRigPoint, 100, 236 + 2 * 34 + 1, kNoPoint) == 236);
	CHECK(rigs.LookSteadyUntil(kRigPoint, 100, 236 + 2 * 34, kNoPoint) == 236 + 2 * 34);

	// A gap of more than three sample intervals: the rig stopped in between.
	rigs.Record(kRigPoint, 236 + 3 * 34 + 1);
	CHECK(rigs.LookSteadyUntil(kRigPoint, 100, 400, kNoPoint) == 236 + 3 * 34 + 1);
	// A new scene ends it at its sample; so does another point.
	state.jumped = true;
	state.jumpCause = RigJump::NewScene;
	rigs.Record(kRigPoint, 400);
	CHECK(rigs.LookSteadyUntil(kRigPoint, 339, 500, kNoPoint) == 400);
	state.point = 3;
	rigs.Record(kRigPoint, 434);
	CHECK(rigs.LookSteadyUntil(kRigPoint, 400, 500, kNoPoint) == 500);
	CHECK(rigs.LookSteadyUntil(kRigPoint, 400, 500, 2) == 434);
}
