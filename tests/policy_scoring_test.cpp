// Copyright 2026 ETF2L Contributors, Dave
//
// The policy's scoring of a player's future, and the timing rules of forced
// shots.
#include "director/candidates.h"
#include "director/policy.h"
#include "director/policy_scoring.h"
#include "test.h"

using namespace director;

namespace {

PlayerSample AliveSample(int tick, int playerClass) {
	PlayerSample sample;
	sample.tick = tick;
	sample.alive = true;
	sample.team = kTeamRed;
	sample.playerClass = playerClass;
	return sample;
}

}  // namespace

TEST(ScoringWeighsKillsUbersAndDamageByTime) {
	const int broadcastTick = 1000;
	const int windowTicks = 400;
	Timeline timeline;
	Fact fact;
	fact.Set(broadcastTick, FactKind::Kill, 1, 3, 4, kNoPoint, kTeamRed);
	timeline.Add(fact);
	fact.Set(broadcastTick + windowTicks / 2, FactKind::UberDeploy, 2, 1, 0, kNoPoint, kTeamRed);
	timeline.Add(fact);
	fact.Set(broadcastTick + windowTicks, FactKind::Damage, 1, 3, 100, kNoPoint, kTeamRed);
	timeline.Add(fact);
	fact.Set(broadcastTick + windowTicks + 1, FactKind::Kill, 1, 3, 0, kNoPoint, kTeamRed);
	timeline.Add(fact);

	Snapshots snapshots;
	snapshots.Add(1, AliveSample(broadcastTick, kClassSoldier));
	PlayerSample medic = AliveSample(broadcastTick, kClassMedic);
	medic.uberCharge = 0.95f;
	snapshots.Add(2, medic);

	// Kill now, uber received halfway, 100 damage at the window's end; the
	// kill past the window does not count.
	CHECK(PlayerFutureScore(timeline, snapshots, 1, broadcastTick, windowTicks) ==
	      60.0f + 80.0f * 0.75f + 50.0f * 0.5f);
	// Uber given halfway, and a ready uber.
	CHECK(PlayerFutureScore(timeline, snapshots, 2, broadcastTick, windowTicks) == 40.0f * 0.75f + kScoreUberReady);
	// The victim of the kill in the window, and its assister.
	CHECK(PlayerFutureScore(timeline, snapshots, 3, broadcastTick, windowTicks) == kScoreDeath);
	CHECK(PlayerFutureScore(timeline, snapshots, 4, broadcastTick, windowTicks) == kScoreAssist);

	CHECK(TimeWeight(0, windowTicks) == 1.0f);
	CHECK(TimeWeight(windowTicks, windowTicks) == kScoreFarWeight);
	CHECK(TimeWeight(10, 0) == 1.0f);
}

TEST(EventsGoStaleAfterTheirTailAndTooLateBeforeTheirLead) {
	const float tickInterval = 0.015f;
	// 2.5 seconds are 167 ticks.
	CHECK(!IsStale(1000, 1166, kKillTailSeconds, tickInterval));
	CHECK(IsStale(1000, 1167, kKillTailSeconds, tickInterval));
	// 0.5 seconds are 34 ticks: a cut at 966 still leads the event enough.
	CHECK(!IsTooLate(1000, 966, kKillLatestLeadSeconds, tickInterval));
	CHECK(IsTooLate(1000, 967, kKillLatestLeadSeconds, tickInterval));
	CHECK(TicksToSecondsAhead(1000, 1200, tickInterval) == 0.0f);
	CHECK(TicksToSecondsAhead(1100, 1000, tickInterval) == 100.0f * tickInterval);
}

TEST(KillsCutAheadByAVariedLead) {
	PolicyInput input;
	input.leadTicks = 134;
	CHECK(MaxLeadTicks(input) == 201);

	Fact roundStart;
	roundStart.Set(5000, FactKind::RoundStart, 0, 0, 0, kNoPoint, 0);
	CHECK(CutTickFor(roundStart, input) == 5000 - 134);

	for (int actor = 1; actor <= 12; actor++) {
		Fact kill;
		kill.Set(5000 + actor * 37, FactKind::Kill, actor, 13 - actor, 0, kNoPoint, kTeamRed);
		int lead = kill.tick - CutTickFor(kill, input);
		CHECK(lead >= RoundToNearest(134.0f * kLeadFactorMin));
		CHECK(lead <= MaxLeadTicks(input));
		CHECK(CutTickFor(kill, input) == CutTickFor(kill, input));
	}
}
