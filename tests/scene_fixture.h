// Copyright 2026 ETF2L Contributors, Dave
//
// A constructed match for the planned rigs' scenes: one control point at
// the origin, players moved along straight lines, every 4 ticks, facts and
// objective samples added by the test, and the stores in a PlanInputs. And
// a push through a wall's gap, into a SceneFixture or a director's stores.
#pragma once

#include <algorithm>
#include <cmath>

#include "box_world.h"
#include "director/objective.h"
#include "director/planned_rigs.h"
#include "director/rigs.h"
#include "director/snapshots.h"
#include "director/timeline.h"
#include "director/world.h"

namespace test {

class SceneFixture {
public:
	static constexpr float kInterval = 0.015f;
	static constexpr int kSampleTicks = 4;

	SceneFixture() : objective_(OnePointMap()) {}

	static int Ticks(float seconds) { return static_cast<int>(std::ceil(seconds / kInterval)); }

	// The player walks from `from` at `speed` units per second along
	// `direction` from startTick on, samples every 4 ticks from firstTick up
	// to lastTick; before startTick they stand at from.
	void AddWalker(int client, int team, int playerClass, director::Vec3 from, director::Vec3 direction, float speed,
	               int startTick, int firstTick, int lastTick) {
		for (int tick = firstTick; tick <= lastTick; tick += kSampleTicks) {
			float seconds = tick > startTick ? static_cast<float>(tick - startTick) * kInterval : 0.0f;
			director::PlayerSample sample;
			sample.tick = tick;
			sample.origin = from + direction * (speed * seconds);
			sample.team = team;
			sample.playerClass = playerClass;
			sample.alive = true;
			sample.onGround = true;
			sample.health = 100;
			snapshots_.Add(client, sample);
		}
	}
	// A sample of its own (in tick order with the client's others).
	void AddSample(int client, const director::PlayerSample &sample) { snapshots_.Add(client, sample); }

	void AddFact(int tick, director::FactKind kind, int actor = 0, int affected = 0, int amount = 0, int team = 0,
	             int point = -1) {
		director::Fact fact;
		fact.Set(tick, kind, actor, affected, amount, point, team);
		timeline_.Add(fact);
	}
	// The point's owner (0 neutral) and whether it is contested, from tick on.
	void AddObjective(int tick, int owner) {
		director::ObjectiveSample sample;
		sample.tick = tick;
		sample.contestedPoint = 0;
		sample.frontlinePoint = 0;
		sample.roundActive = true;
		sample.owners[0] = owner;
		objective_.AddSample(sample);
	}

	director::PlanInputs Inputs(int broadcastTick, int lookaheadTick) const {
		return director::PlanInputs{snapshots_, timeline_, objective_, rigs_, world_,
		                            kInterval,  broadcastTick, lookaheadTick, 700.0f};
	}
	// The same in another world, with a free space to route in and a memo
	// of the chokes found.
	director::PlanInputs Inputs(int broadcastTick, int lookaheadTick, const director::World &world,
	                            director::FreeSpace &space, director::ChokeMemo &chokes) const {
		director::PlanInputs inputs{snapshots_, timeline_, objective_, rigs_, world,
		                            kInterval,  broadcastTick, lookaheadTick, 700.0f};
		inputs.space = &space;
		inputs.chokes = &chokes;
		return inputs;
	}
	director::Snapshots &Snapshots() { return snapshots_; }

private:
	static director::MapInfo OnePointMap() {
		director::MapInfo map;
		map.name = "cp_constructed";
		director::ControlPoint point;
		point.index = 0;
		map.points.push_back(point);
		return map;
	}

	director::Snapshots snapshots_;
	director::Timeline timeline_;
	director::Objective objective_;
	director::Rigs rigs_;
	director::OpenWorld world_;
};

constexpr int kPushStart = 1000;
// The wall across the way to the point at the origin, 200 units deep, and
// its gap, the choke: 300 units wide around y 250.
constexpr float kWallX = -1100.0f;
constexpr float kGapFrom = 100.0f;
constexpr float kGapTo = 400.0f;

inline BoxWorld ChokedWorld() {
	BoxWorld world({-3000.0f, -3000.0f, -100.0f}, {3000.0f, 3000.0f, 1000.0f});
	world.AddBox({kWallX - 100.0f, -3000.0f, -100.0f}, {kWallX + 100.0f, kGapFrom, 1000.0f});
	world.AddBox({kWallX - 100.0f, kGapTo, -100.0f}, {kWallX + 100.0f, 3000.0f, 1000.0f});
	return world;
}

// RED (attacking BLU's point at the origin) comes from x -1500 through the
// gap: its medic and, unless walkers is 1, three teammates walk at 300 u/s
// from kPushStart on; with turnBackAfter > 0 they turn round after that many
// seconds. Two BLU defenders stand on the point, dying at defendersDie
// unless 0; a RED soldier damages one 4 s after kPushStart. The round starts
// at tick 500, where both teams stand then. Match has SceneFixture's
// AddObjective, AddFact and AddSample.
template <typename Match>
void AddPush(Match &match, float turnBackAfter, int defendersDie, int walkers = 4) {
	using namespace director;
	match.AddObjective(500, kTeamBlue);
	match.AddFact(500, FactKind::RoundStart);
	match.AddFact(kPushStart + SceneFixture::Ticks(4.0f), FactKind::Damage, 2, 5, 50, kTeamRed);
	for (int client = 1; client <= 4; client++) {
		for (int tick = 500; tick <= 3000; tick += SceneFixture::kSampleTicks) {
			float seconds = tick > kPushStart ? static_cast<float>(tick - kPushStart) * SceneFixture::kInterval : 0.0f;
			float forward = client <= walkers ? std::min(seconds, 1450.0f / 300.0f) : 0.0f;  // up to the point
			if (turnBackAfter > 0.0f && seconds > turnBackAfter) {
				forward = turnBackAfter - (seconds - turnBackAfter);
			}
			PlayerSample sample;
			sample.tick = tick;
			sample.origin = {-1500.0f + 300.0f * forward, 150.0f + static_cast<float>(client) * 40.0f, 0.0f};
			sample.team = kTeamRed;
			sample.playerClass = client == 1 ? kClassMedic : kClassSoldier;
			sample.alive = true;
			sample.onGround = true;
			match.AddSample(client, sample);
		}
	}
	for (int client = 5; client <= 6; client++) {
		for (int tick = 500; tick <= 3000; tick += SceneFixture::kSampleTicks) {
			PlayerSample sample;
			sample.tick = tick;
			sample.origin = {200.0f, static_cast<float>(client) * 60.0f, 0.0f};
			sample.team = kTeamBlue;
			sample.playerClass = kClassSoldier;
			sample.alive = defendersDie == 0 || tick < defendersDie;
			match.AddSample(client, sample);
		}
	}
}

}  // namespace test
