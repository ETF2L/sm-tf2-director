// Copyright 2026 ETF2L Contributors, Dave
//
// The jump rig: a soldier's or demoman's blast jump that damages or kills
// someone soon after the takeoff, seen from the side that sees the whole arc
// and the target, far enough back to fit the flight.
#include <algorithm>
#include <cmath>

#include "director/planned_rigs.h"
#include "director/rig_math.h"
#include "director/world.h"
#include "rig_shared.h"

namespace director {

namespace {

// The arc is judged at this step.
constexpr float kArcStepSeconds = 0.25f;
// The flight's longest time without a landing.
constexpr float kLongestFlightSeconds = 4.0f;

bool IsBlaster(const PlayerSample &sample) {
	return sample.playerClass == kClassSoldier || sample.playerClass == kClassDemoman;
}

bool EyeAt(const PlanInputs &inputs, int client, int tick, Vec3 &eye) {
	PlayerSample sample;
	if (!inputs.snapshots.GetInterpolated(client, std::min(tick, inputs.lookaheadTick), sample) || !sample.alive) {
		return false;
	}
	eye = sample.origin;
	eye.z += kEyeHeight;
	return true;
}

// The jumper's eyes over the shot and the target's chest at the hit.
struct Arc {
	std::vector<Vec3> points;
	Vec3 mins, maxs;
	Vec3 center;
	Vec3 travel;  // horizontal, unit length
};

// From fromTick (the shot's start, or before the takeoff) to the scene's end.
Arc ArcOf(const PlanInputs &inputs, const PlannedScene &scene, int fromTick) {
	Arc arc;
	int step = std::max(1, inputs.Ticks(kArcStepSeconds));
	int from = fromTick;
	for (int tick = from; tick <= scene.endTick; tick += step) {
		Vec3 eye;
		if (EyeAt(inputs, scene.subject, tick, eye)) {
			arc.points.push_back(eye);
		}
	}
	Vec3 target;
	if (scene.target != 0 && EyeAt(inputs, scene.target, scene.eventTick, target)) {
		target.z += kChestHeight - kEyeHeight;
		arc.points.push_back(target);
	}
	if (arc.points.empty()) {
		return arc;
	}
	arc.mins = arc.maxs = arc.points.front();
	for (const Vec3 &point : arc.points) {
		for (int axis = 0; axis < 3; axis++) {
			arc.mins[axis] = std::min(arc.mins[axis], point[axis]);
			arc.maxs[axis] = std::max(arc.maxs[axis], point[axis]);
		}
	}
	arc.center = (arc.mins + arc.maxs) * 0.5f;
	Vec3 takeoff;
	EyeAt(inputs, scene.subject, scene.startTick, takeoff);
	Vec3 flat = scene.place - takeoff;
	flat.z = 0.0f;
	arc.travel = Length(flat) > 1.0f ? Normalize(flat) : Vec3{1.0f, 0.0f, 0.0f};
	return arc;
}

// True if the view from camera stays open while it follows the jumper: the
// mean of SpotViewCoverage towards the arc's first, middle and last point
// is at most spotMaxCovered.
bool IsArcViewOpen(const World &world, Vec3 camera, const Arc &arc, const PlanTuning &tuning) {
	size_t last = arc.points.size() - 1;
	return IsViewOpen(camera, {arc.points[0], arc.points[last / 2], arc.points[last]}, world, tuning);
}

// Chooses the side spot: around the flight, the sides first, then towards
// its ends, a few distances and heights; the one that sees the most of the
// arc, preferring an open view, the side, the fitting distance and room.
// Once the step's trace budget is spent, the best of those judged so far.
bool ChooseJumpSpot(const PlanInputs &inputs, const Arc &arc, const PlanTuning &tuning, Vec3 &spot) {
	float span = std::max({std::fabs(Dot(arc.maxs - arc.mins, arc.travel)), arc.maxs.z - arc.mins.z,
	                       Length(Vec3{arc.maxs.x - arc.mins.x, arc.maxs.y - arc.mins.y, 0.0f})});
	float fitting = RigClamp(span / (2.0f * tuning.jumpFitShare), tuning.jumpMinDistance, tuning.jumpMaxDistance);
	// Degrees from the side, both sides.
	static const float turns[] = {0.0f, 30.0f, -30.0f, 60.0f, -60.0f};
	static const float sides[] = {1.0f, -1.0f};
	static const float distanceShares[] = {1.0f, 0.75f, 1.25f, 0.5f};
	static const float heightShares[] = {1.0f, 0.4f, 1.8f};
	float travelYaw = std::atan2(arc.travel.y, arc.travel.x);

	SpotChoice<Vec3> chosen;
	for (float sign : sides) {
		for (float turn : turns) {
			float yaw = travelYaw + sign * (kPi * 0.5f) + DegToRad(turn);
			Vec3 away{std::cos(yaw), std::sin(yaw), 0.0f};
			for (float distanceShare : distanceShares) {
				for (float heightShare : heightShares) {
					// With the step's trace budget spent, the best of the spots judged.
					if (inputs.IsBudgetSpent()) {
						break;
					}
					// Never farther than jumpMaxDistance: a long flight is seen
					// from nearer, the camera turning along with the jumper.
					float distance = std::min(fitting * distanceShare, tuning.jumpMaxDistance);
					Vec3 candidate = arc.center + away * distance;
					candidate.z += distance * tuning.jumpHeightShare * heightShare;
					if (!RigBoxFits(inputs.world, candidate, tuning.hull)) {
						continue;
					}
					// A side view keeps its distance from the whole flight.
					bool isNearTheArc = false;
					for (const Vec3 &point : arc.points) {
						isNearTheArc = isNearTheArc || Distance(point, candidate) < tuning.jumpNearestDistance;
					}
					if (isNearTheArc) {
						continue;
					}
					int seen = 0;
					for (const Vec3 &point : arc.points) {
						seen += Sees(inputs.world, candidate, point) ? 1 : 0;
					}
					float share = static_cast<float>(seen) / static_cast<float>(arc.points.size());
					float score = share * 20.0f + RoomAroundCamera(candidate, inputs.world, tuning.spotRoomDistance) -
					              std::fabs(turn) / 60.0f - std::fabs(1.0f - distanceShare) -
					              std::fabs(1.0f - heightShare) * 0.3f;
					if (!chosen.CanTake(score)) {
						continue;
					}
					chosen.Offer(candidate, score, IsArcViewOpen(inputs.world, candidate, arc, tuning));
				}
			}
		}
	}
	if (chosen.Found()) {
		spot = chosen.Best();
	}
	return chosen.Found();
}

}  // namespace

PlannedScene JumpPlan::Scene(const PlanInputs &inputs, const PlanTuning &tuning) const {
	PlannedScene scene;
	scene.type = PlannedRigType::Jump;
	scene.subject = jumper;
	scene.startTick = takeoffTick;
	scene.eventTick = target != 0 ? hitTick : landingTick;
	scene.endTick = scene.eventTick + inputs.Ticks(tuning.jumpAfterSeconds);
	scene.target = target;
	scene.place = landing;
	scene.key = takeoffTick;
	return scene;
}

bool FindBlastJump(const PlanInputs &inputs, int client, int fromTick, int toTick, const PlanTuning &tuning,
                   JumpPlan &plan) {
	const Timeline &timeline = inputs.timeline;
	int until = std::min(toTick, inputs.lookaheadTick);
	for (int index = timeline.FirstIndexAtOrAfter(fromTick); index < timeline.Length(); index++) {
		const Fact &jump = timeline.Get(index);
		if (jump.tick > until) {
			break;
		}
		PlayerSample sample;
		if (jump.kind != FactKind::Jump || jump.actor != client || !inputs.snapshots.GetAt(client, jump.tick, sample) ||
		    !IsBlaster(sample)) {
			continue;
		}

		plan = JumpPlan{};
		plan.jumper = client;
		plan.takeoffTick = jump.tick;
		int hitUntil = std::min(jump.tick + inputs.Ticks(tuning.jumpHitSeconds), inputs.lookaheadTick);
		for (int at = index + 1; at < timeline.Length(); at++) {
			const Fact &fact = timeline.Get(at);
			if (fact.tick > hitUntil) {
				break;
			}
			bool hitsOther = (fact.kind == FactKind::Damage || fact.kind == FactKind::Kill) && fact.actor == client &&
			                 fact.affected != client && fact.affected != 0;
			if (hitsOther) {
				plan.hitTick = fact.tick;
				plan.target = fact.affected;
				break;
			}
		}
		if (plan.hitTick == 0) {
			continue;
		}

		int earliestLanding = jump.tick + inputs.Ticks(tuning.jumpMinAirSeconds);
		int latest = std::min(jump.tick + inputs.Ticks(kLongestFlightSeconds), inputs.lookaheadTick);
		plan.landingTick = latest;
		for (int at = earliestLanding; at <= latest; at += tuning.poseTicks) {
			PlayerSample landing;
			if (inputs.snapshots.GetAt(client, at, landing) && (landing.onGround || !landing.alive)) {
				plan.landingTick = at;
				break;
			}
		}
		PlayerSample landed;
		inputs.snapshots.GetInterpolated(client, plan.landingTick, landed);
		plan.landing = landed.origin;
		return true;
	}
	return false;
}

JumpCamera ChooseJumpCamera(const PlanInputs &inputs, const PlannedScene &scene, const PlanTuning &tuning) {
	JumpCamera camera;
	Arc arc = ArcOf(inputs, scene, scene.startTick - inputs.Ticks(tuning.jumpBeforeSeconds));
	if (arc.points.empty()) {
		return camera;
	}
	camera.hasArc = true;
	camera.center = arc.center;
	camera.firstEye = arc.points.front();
	if (!ChooseJumpSpot(inputs, arc, tuning, camera.spot)) {
		// No spot around fits: from behind the takeoff, above it, which sees
		// nothing the policy would take the shot for.
		camera.spot = arc.center - arc.travel * tuning.jumpMinDistance;
		camera.spot.z += tuning.jumpMinDistance * tuning.jumpHeightShare;
		return camera;
	}
	int seen = 0;
	for (const Vec3 &point : arc.points) {
		seen += Sees(inputs.world, camera.spot, point) ? 1 : 0;
	}
	camera.seenShare = static_cast<float>(seen) / static_cast<float>(arc.points.size());
	return camera;
}

bool IsJumpArcKnown(const PlanInputs &inputs, const PlannedScene &scene) {
	int lastRead = std::max({scene.startTick, scene.eventTick, scene.endTick});
	return inputs.lookaheadTick >= lastRead;
}

std::vector<PlanTarget> JumpTargets(const PlanInputs &inputs, const PlannedScene &scene, SceneMemory &memory,
                                    int fromTick, int toTick, const PlanTuning &tuning) {
	int count = (toTick - fromTick) / tuning.poseTicks + 1;
	std::vector<PlanTarget> targets(static_cast<size_t>(count));
	JumpCamera camera = memory.hasJumpCamera ? memory.jumpCamera : ChooseJumpCamera(inputs, scene, tuning);
	if (!camera.hasArc) {
		return targets;
	}
	if (!memory.hasSpot) {
		memory.hasSpot = true;
		memory.spotTick = inputs.broadcastTick;
		memory.spot = camera.spot;
	}

	Vec3 lastEye = camera.firstEye;
	for (int index = 0; index < count; index++) {
		int tick = fromTick + index * tuning.poseTicks;
		Vec3 eye;
		if (EyeAt(inputs, scene.subject, tick, eye)) {
			lastEye = eye;
		}
		PlanTarget &target = targets[static_cast<size_t>(index)];
		target.valid = true;
		target.look = lastEye;
		target.origin = memory.spot + (lastEye - camera.center) * tuning.jumpDriftShare;
		target.anchor = memory.spot;
	}
	return targets;
}

}  // namespace director
