// Copyright 2026 ETF2L Contributors, Dave
//
// The rollout rig: at a round's start the camera flies backwards along a
// team's way to the contested point, ahead of its medic (or its biggest
// group without one) and above its eyes, looking back at it.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

#include "director/candidates.h"
#include "director/planned_rigs.h"
#include "director/rig_math.h"
#include "director/timeline_log.h"
#include "director/world.h"
#include "rig_shared.h"

namespace director {

namespace {

// How far ahead of the subject's place the way to the point is looked up at
// most (within the lookahead): the frozen seconds before a round goes live
// and the time to cover the distance ahead.
constexpr float kWayAheadSeconds = 12.0f;
// A rollout half's scene key: the live tick times this plus the half (an
// odd key is the second half, IsRolloutSecondHalf), positive for every tick
// a log may hold.
constexpr int64_t kRolloutKeyPerTick = 2;
static_assert(int64_t{kMaxLogTick} <= (std::numeric_limits<int64_t>::max() - 1) / kRolloutKeyPerTick,
              "a rollout's key must hold every tick a log may hold");

bool IsTeamMember(const PlayerSample &sample, int team) {
	return sample.alive && sample.team == team;
}

int MedicOf(const Snapshots &snapshots, int team, int tick) {
	for (int client = 1; client <= kMaxPlayers; client++) {
		PlayerSample sample;
		if (snapshots.GetAt(client, tick, sample) && IsTeamMember(sample, team) &&
		    sample.playerClass == kClassMedic) {
			return client;
		}
	}
	return 0;
}

// The centroid of the team's biggest group at tick: the players within the
// group radius of the player with the most teammates that near.
bool GroupCentroid(const Snapshots &snapshots, int team, int tick, float radius, Vec3 &centroid) {
	std::vector<Vec3> members;
	for (int client = 1; client <= kMaxPlayers; client++) {
		PlayerSample sample;
		if (snapshots.GetInterpolated(client, tick, sample) && IsTeamMember(sample, team)) {
			members.push_back(sample.origin);
		}
	}
	if (members.empty()) {
		return false;
	}
	size_t best = 0;
	int bestCount = -1;
	for (size_t index = 0; index < members.size(); index++) {
		int count = 0;
		for (const Vec3 &other : members) {
			count += Distance(other, members[index]) <= radius ? 1 : 0;
		}
		if (count > bestCount) {
			best = index;
			bestCount = count;
		}
	}
	Vec3 sum;
	for (const Vec3 &other : members) {
		if (Distance(other, members[best]) <= radius) {
			sum = sum + other;
		}
	}
	centroid = sum * (1.0f / static_cast<float>(bestCount));
	return true;
}

// The subject's origin (at the feet) at tick: the medic while alive, else
// the team's biggest group.
bool SubjectOrigin(const PlanInputs &inputs, int team, int medic, int tick, const PlanTuning &tuning, Vec3 &origin) {
	int readTick = std::min(tick, inputs.lookaheadTick);
	PlayerSample sample;
	if (medic != 0 && inputs.snapshots.GetInterpolated(medic, readTick, sample) && IsTeamMember(sample, team)) {
		origin = sample.origin;
		return true;
	}
	return GroupCentroid(inputs.snapshots, team, readTick, tuning.rolloutGroupRadius, origin);
}

}  // namespace

PlannedScene RolloutPlan::Half(int half, const PlanInputs &inputs, const PlanTuning &tuning) const {
	PlannedScene scene;
	scene.type = PlannedRigType::Rollout;
	scene.subject = medics[half];
	scene.team = teams[half];
	scene.point = point;
	scene.place = place;
	scene.startTick = half == 0 ? liveTick : cutTick;
	scene.endTick = half == 0 ? cutTick : cutTick + inputs.Ticks(tuning.rolloutSecondSeconds);
	scene.key = int64_t{liveTick} * kRolloutKeyPerTick + half;
	return scene;
}

bool FindRollout(const PlanInputs &inputs, int liveTick, const PlanTuning &tuning, RolloutPlan &plan) {
	plan = RolloutPlan{};
	ObjectiveSample objective;
	ControlPointState point;
	if (!inputs.objective.GetAt(liveTick, objective) || objective.contestedPoint == kNoPoint ||
	    !inputs.objective.PointAt(objective.contestedPoint, liveTick, point)) {
		return false;
	}
	plan.liveTick = liveTick;
	plan.point = objective.contestedPoint;
	plan.place = point.position;

	int red = kTeamRed, blue = kTeamBlue;
	int redMedic = MedicOf(inputs.snapshots, red, liveTick), blueMedic = MedicOf(inputs.snapshots, blue, liveTick);
	Vec3 redAt, blueAt;
	if (!SubjectOrigin(inputs, red, redMedic, liveTick, tuning, redAt) ||
	    !SubjectOrigin(inputs, blue, blueMedic, liveTick, tuning, blueAt)) {
		return false;
	}
	bool redFirst;
	if (point.owner == kTeamRed || point.owner == kTeamBlue) {
		redFirst = point.owner != kTeamRed;  // the attackers first
	} else {
		redFirst = Distance(redAt, plan.place) >= Distance(blueAt, plan.place);  // the later team first
	}
	plan.teams[0] = redFirst ? red : blue;
	plan.teams[1] = redFirst ? blue : red;
	plan.medics[0] = redFirst ? redMedic : blueMedic;
	plan.medics[1] = redFirst ? blueMedic : redMedic;
	plan.cutTick = liveTick + inputs.Ticks(tuning.rolloutFirstAfterLiveSeconds);
	return true;
}

bool RolloutSubjectAt(const PlanInputs &inputs, const PlannedScene &scene, int tick, const PlanTuning &tuning,
                      Vec3 &eye) {
	if (!SubjectOrigin(inputs, scene.team, scene.subject, tick, tuning, eye)) {
		return false;
	}
	eye.z += kEyeHeight;
	return true;
}

std::vector<PlanTarget> RolloutTargets(const PlanInputs &inputs, const PlannedScene &scene, int fromTick, int toTick,
                                       const PlanTuning &tuning) {
	int poseTicks = tuning.poseTicks;
	int count = (toTick - fromTick) / poseTicks + 1;
	// The subject's eyes from fromTick on, as far ahead as the way is looked up.
	int wayCount = count + inputs.Ticks(kWayAheadSeconds) / poseTicks;
	std::vector<Vec3> way;
	std::vector<bool> known;
	// Before the round start the players still stand where the last round
	// left them: the camera waits at their spawn.
	int firstTick = scene.eventTick != 0 ? scene.eventTick + inputs.Ticks(tuning.rolloutCutDelaySeconds) : 0;
	for (int index = 0; index < wayCount; index++) {
		Vec3 eye;
		int tick = std::max(fromTick + index * poseTicks, firstTick);
		bool isKnown = tick <= inputs.lookaheadTick && RolloutSubjectAt(inputs, scene, tick, tuning, eye);
		way.push_back(eye);
		known.push_back(isKnown);
	}

	Vec3 placeEye = scene.place;
	placeEye.z += kEyeHeight;
	std::vector<PlanTarget> targets(static_cast<size_t>(count));
	for (int index = 0; index < count; index++) {
		if (!known[static_cast<size_t>(index)]) {
			continue;
		}
		Vec3 eye = way[static_cast<size_t>(index)];
		// Along the way ahead until rolloutAhead units are covered; past its
		// known end, straight on towards the point. Around a corner, only as
		// far as the subject stays in sight.
		Vec3 ahead = eye;
		float left = tuning.rolloutAhead;
		std::vector<Vec3> passed;
		for (int next = index + 1; next < wayCount && known[static_cast<size_t>(next)] && left > 0.0f; next++) {
			float step = Distance(ahead, way[static_cast<size_t>(next)]);
			if (step >= left) {
				ahead = RigLerp(ahead, way[static_cast<size_t>(next)], left / step);
				left = 0.0f;
				break;
			}
			ahead = way[static_cast<size_t>(next)];
			passed.push_back(ahead);
			left -= step;
		}
		while (!passed.empty() && !Sees(inputs.world, ahead, eye)) {
			ahead = passed.back();
			passed.pop_back();
			left = 0.0f;
		}
		if (left > 0.0f) {
			Vec3 towards = Normalize(placeEye - ahead);
			if (Length(towards) == 0.0f) {
				towards = Normalize(ahead - eye);
			}
			Vec3 onwards;
			RigClearPathWithHull(inputs.world, ahead, ahead + towards * left, tuning.hull, onwards);
			ahead = onwards;
		}

		// Above the eyes, lower where a ceiling or a door's lintel hides them.
		Vec3 clear = ahead;
		for (float share : {1.0f, 0.5f}) {
			Vec3 raised = ahead;
			raised.z += tuning.rolloutUp * share;
			Vec3 reached;
			RigClearPathWithHull(inputs.world, ahead, raised, tuning.hull, reached);
			if (Sees(inputs.world, reached, eye)) {
				clear = reached;
				break;
			}
		}

		PlanTarget &target = targets[static_cast<size_t>(index)];
		target.valid = true;
		target.anchor = ahead;
		target.origin = clear;
		target.look = eye;
	}
	return targets;
}

}  // namespace director
