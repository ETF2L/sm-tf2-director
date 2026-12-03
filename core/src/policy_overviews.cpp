// Copyright 2026 ETF2L Contributors, Dave
#include "director/policy_overviews.h"

#include <algorithm>
#include <array>

#include "director/policy_context.h"
#include "director/policy_shot_modes.h"
#include "director/rig_programs.h"

namespace director {

bool FindFightOverview(const PolicyContext &context, const PolicyInput &input, float duration, int lastWideTick,
                       Candidate &candidate) {
	if (lastWideTick != 0 && input.broadcastTick - lastWideTick < context.Ticks(kWideRepeatSeconds)) {
		return false;
	}

	int engaged = CountEngagedPlayers(context, input.broadcastTick);
	float score =
	    kPriorityFightOverview + static_cast<float>(engaged - kOverviewEngagedBase) * kOverviewScorePerPlayer;
	if (context.Planned() && FindPushShot(context, input, duration, std::max(score, kPriorityFightOverview),
	                                      candidate)) {
		return true;
	}
	if (engaged >= kOverviewMinEngaged &&
	    IsRigSteadyFor(context, kRigWide, input.broadcastTick, duration + kOverviewExtraSeconds, duration)) {
		float steady = RigSteadySeconds(context, kRigWide, input.broadcastTick, duration + kOverviewExtraSeconds);
		candidate.SetRig(kRigWide, 0, steady, score, 0, "fight_overview");
		return true;
	}

	ObjectiveSample objective;
	if (!context.GetObjective().GetAt(input.broadcastTick, objective) || objective.contestedPoint == kNoPoint) {
		return false;
	}

	// Objective_GetPoint(objective.contestedPoint): the live point, whose
	// owner decides the attacking team below.
	ControlPointState point;
	if (!context.LivePoint(objective.contestedPoint, point) ||
	    !IsFightGathering(context, point.position, input.broadcastTick)) {
		return false;
	}

	float onPointRig =
	    PointRigSeconds(context, objective.contestedPoint, input.broadcastTick, duration + kOverviewExtraSeconds);
	if (onPointRig >= duration) {
		candidate.SetRig(kRigPoint, 0, onPointRig, kPriorityFightOverview, 0, "point_overview");
		return true;
	}

	int camera = input.useMapCameras ? FindCameraForPoint(context.GetCameras(), context.world, point) : kNoCamera;
	if (camera != kNoCamera) {
		candidate.SetCamera(camera, 0, duration, kPriorityFightOverview, 0, "point_overview");
		return true;
	}

	Vec3 lookAt;
	Vec3 towardSide;
	FrameAroundPoint(context, point, AttackingTeam(point), input.broadcastTick, lookAt, towardSide);

	Vec3 origin;
	Vec3 angles;
	if (!ComputedCameraFind(context.director, input.broadcastTick, lookAt, towardSide, context.world, origin,
	                        angles)) {
		return false;
	}

	candidate.SetComputedCamera(origin, angles, 0, duration, kPriorityFightOverview, 0, "point_overview");
	return true;
}

bool FindPushShot(const PolicyContext &context, const PolicyInput &input, float duration, float score,
                  Candidate &candidate) {
	const PlanTuning &tuning = context.Tuning();
	PlanInputs inputs = context.Plan();
	int from = input.broadcastTick - context.Ticks(tuning.pushOfferSeconds);
	int longest = input.broadcastTick + input.maxShotTicks;
	bool found = false;
	for (int team = kTeamRed; team <= kTeamBlue; team++) {
		PushPlan plan;
		if (!FindPush(inputs, team, from, input.broadcastTick, tuning, plan)) {
			continue;
		}
		float seconds = context.SecondsAhead(std::min(plan.endTick, longest), input.broadcastTick);
		if (seconds < duration || (found && plan.startTick <= candidate.scene.startTick)) {
			continue;
		}
		candidate.SetRig(PlannedRigIndex(PlannedRigType::Push), plan.medic, seconds, score, 0, "push");
		candidate.scene = plan.Scene();
		found = true;
	}
	return found;
}

bool BuildForcedPush(const PolicyContext &context, const PolicyInput &input, int64_t shownPushKey, bool dueNow,
                     int horizon, Candidate &candidate, int &dueTick) {
	if (!context.Planned()) {
		return false;
	}
	const PlanTuning &tuning = context.Tuning();
	PlanInputs inputs = context.Plan();
	int broadcastTick = input.broadcastTick;
	int before = context.Ticks(tuning.pushBeforeSeconds);
	int from = broadcastTick - context.Ticks(kPushLateSeconds) + before;
	int until = (dueNow ? broadcastTick : std::max(broadcastTick, horizon)) + before;
	bool found = false;
	for (int team = kTeamRed; team <= kTeamBlue; team++) {
		PushPlan plan;
		if (!FindPush(inputs, team, from, until, tuning, plan) || plan.Scene().key == shownPushKey) {
			continue;
		}
		int start = std::max(plan.startTick, broadcastTick);
		if (plan.endTick - start < input.minShotTicks || (found && plan.startTick >= dueTick)) {
			continue;
		}
		int longest = std::min(plan.endTick, start + input.maxShotTicks);
		candidate.SetRig(PlannedRigIndex(PlannedRigType::Push), plan.medic, context.SecondsAhead(longest, start),
		                 kPriorityPush, 0, "push");
		candidate.scene = plan.Scene();
		dueTick = plan.startTick;
		found = true;
	}
	return found;
}

bool BuildPushAfterUber(const PolicyContext &context, const PolicyInput &input, bool currentOver, int64_t shownPushKey,
                        bool dueNow, Candidate &candidate, int &dueTick) {
	if (!context.Planned()) {
		return false;
	}
	const Timeline &timeline = context.GetTimeline();
	PlanInputs inputs = context.Plan();
	int broadcastTick = input.broadcastTick;
	int uberShotTicks = context.Ticks(kUberSeconds);
	int earliest = broadcastTick - context.Ticks(kUberSeconds + context.Tuning().pushMaxSeconds);
	bool found = false;
	for (int index = timeline.FirstIndexAtOrAfter(earliest); index < timeline.Length(); index++) {
		const Fact &uber = timeline.Get(index);
		if (uber.tick > broadcastTick) {
			break;
		}
		PlayerSample medic;
		if (uber.kind != FactKind::UberDeploy || !context.GetSnapshots().GetAt(uber.actor, uber.tick, medic)) {
			continue;
		}
		PushPlan plan;
		if (!FindPushOfUber(inputs, medic.team, uber.actor, uber.tick, context.Tuning(), plan)) {
			continue;
		}
		// Due at the push's start while the uber's shot is on air (the push
		// takes it over), else when the uber's shot ends: its length after
		// the uber.
		bool showsThisUber = input.hasCurrent && input.currentKind == ShotKind::FirstPerson &&
		                     input.currentEventTick == uber.tick;
		int due = uber.tick + uberShotTicks;
		if (showsThisUber) {
			due = currentOver ? std::min(broadcastTick, plan.startTick) : plan.startTick;
		}
		int from = std::max(broadcastTick, due);
		if ((dueNow && broadcastTick < due) || plan.Scene().key == shownPushKey ||
		    plan.endTick - from < input.minShotTicks) {
			continue;
		}
		int until = std::min(plan.endTick, broadcastTick + input.maxShotTicks);
		candidate.SetRig(PlannedRigIndex(PlannedRigType::Push), plan.medic, context.SecondsAhead(until, broadcastTick),
		                 kPriorityKill, uber.tick, "push");
		candidate.scene = plan.Scene();
		dueTick = due;
		found = true;
	}
	return found;
}

int CountEngagedPlayers(const PolicyContext &context, int tick) {
	std::array<Vec3, kMaxPlayers + 1> positions{};
	std::array<int, kMaxPlayers + 1> teams{};
	int count = 0;
	for (int client = 1; client <= kMaxPlayers; client++) {
		PlayerSample sample;
		if (!context.GetSnapshots().GetAt(client, tick, sample) || !sample.alive || sample.team < kTeamRed ||
		    sample.team > kTeamBlue) {
			continue;
		}
		positions[static_cast<size_t>(count)] = sample.origin;
		teams[static_cast<size_t>(count)] = sample.team;
		count++;
	}

	int engaged = 0;
	for (size_t i = 0; i < static_cast<size_t>(count); i++) {
		for (size_t j = 0; j < static_cast<size_t>(count); j++) {
			if (teams[i] != teams[j] && Distance(positions[i], positions[j]) <= kEngagedRadius) {
				engaged++;
				break;
			}
		}
	}

	return engaged;
}

bool FindEstablishingShot(const PolicyContext &context, const PolicyInput &input, int lastWideTick,
                          Candidate &candidate) {
	if (lastWideTick != 0 && input.broadcastTick - lastWideTick < context.Ticks(kEstablishingIntervalSeconds)) {
		return false;
	}

	if (!IsRigSteadyFor(context, kRigWide, input.broadcastTick, kEstablishingSeconds, kEstablishingSeconds)) {
		return false;
	}

	candidate.SetRig(kRigWide, 0, kEstablishingSeconds, kPriorityEstablishing, 0, "establishing");
	return true;
}

bool CurrentWideShotCovers(const PolicyContext &context, const PolicyInput &input, const Candidate &forced) {
	if (!input.hasCurrent || input.currentKind != ShotKind::Rig || !IsWorldRig(input.currentRig) ||
	    forced.kind == ShotKind::Fixed) {
		return false;
	}

	if (context.Planned()) {
		// A planned shot of its own (the rollout's second half) is never shown
		// by another shot.
		return !IsPlannedRig(forced.rig) && PlannedShotCovers(context, input, forced);
	}

	RigSample rig;
	if (!context.GetRigs().GetAt(input.currentRig, forced.eventTick, rig) ||
	    !IsRigSteadyFor(context, input.currentRig, input.broadcastTick, forced.duration, forced.duration)) {
		return false;
	}

	return IsInWideView(context, rig, forced.target, forced.eventTick) &&
	       (forced.target2 == 0 || IsInWideView(context, rig, forced.target2, forced.eventTick));
}

bool PlannedShotCovers(const PolicyContext &context, const PolicyInput &input, const Candidate &forced) {
	PlanPose pose;
	const PlannedRigs &planned = context.director.GetPlannedRigs();
	if (!planned.IsOnAir() || !planned.PoseAt(forced.eventTick, pose) || !IsRigSteadyFor(context, input.currentRig,
	    input.broadcastTick, forced.duration, forced.duration)) {
		return false;
	}

	const PlanTuning &tuning = context.Tuning();
	auto shows = [&](int client) {
		PlayerSample sample;
		if (client <= 0 || client > kMaxPlayers || !context.GetSnapshots().GetInterpolated(client, forced.eventTick,
		                                                                                     sample)) {
			return false;
		}
		Vec3 chest = sample.origin;
		chest.z += kPointLookHeight * 0.6f;
		Vec3 toPlayer = chest - pose.origin;
		if (Length(toPlayer) > tuning.coverDistance) {
			return false;
		}
		bool inView = DegreesBetween(Normalize(toPlayer), pose.direction) <= tuning.coverAngle;
		return inView && !context.world.TraceRay(pose.origin, chest, Mask::Visible).hit;
	};
	return shows(forced.target) && (forced.target2 == 0 || shows(forced.target2));
}

bool IsInWideView(const PolicyContext &context, const RigSample &rig, int client, int tick) {
	PlayerSample sample;
	if (client <= 0 || client > kMaxPlayers || !context.GetSnapshots().GetAt(client, tick, sample)) {
		return false;
	}

	Vec3 toPlayer = sample.origin - rig.origin;
	if (Length(toPlayer) > kWideCoverDistance) {
		return false;
	}

	Vec3 toLook = rig.look - rig.origin;
	toPlayer = NativeNormalizeVector(toPlayer);
	toLook = NativeNormalizeVector(toLook);
	return Dot(toPlayer, toLook) >= Cosine(kWideCoverAngle * kFloatPi / 180.0f);
}

int AttackingTeam(const ControlPointState &point) {
	return point.owner == kTeamRed ? kTeamBlue : kTeamRed;
}

void FrameAroundPoint(const PolicyContext &context, const ControlPointState &point, int attackingTeam,
                      int broadcastTick, Vec3 &lookAt, Vec3 &towardSide) {
	Vec3 attackers;
	int attackerCount = TeamCentroidNear(context, point.position, attackingTeam, broadcastTick, attackers);
	int defenderCount = 0;
	Vec3 defenders;
	for (int team = kTeamRed; team <= kTeamBlue; team++) {
		if (team != attackingTeam) {
			defenderCount = TeamCentroidNear(context, point.position, team, broadcastTick, defenders);
		}
	}

	lookAt = point.position;
	lookAt.z += kPointLookHeight;

	if (attackerCount > 0 && defenderCount > 0) {
		towardSide = attackers - defenders;
	} else if (attackerCount > 0) {
		towardSide = attackers - point.position;
	} else {
		towardSide.x = 1.0f;
		towardSide.y = 0.0f;
	}

	towardSide.z = 0.0f;
	if (Length(towardSide) < 1.0f) {
		towardSide.x = 1.0f;
		towardSide.y = 0.0f;
	}
	towardSide = NativeNormalizeVector(towardSide);
}

int TeamCentroidNear(const PolicyContext &context, Vec3 position, int team, int broadcastTick, Vec3 &centroid) {
	centroid = Vec3{};

	int count = 0;
	for (int client = 1; client <= kMaxPlayers; client++) {
		PlayerSample sample;
		if (!context.GetSnapshots().GetAt(client, broadcastTick, sample) || !sample.alive || sample.team != team) {
			continue;
		}

		if (Distance(sample.origin, position) > kFightRadius) {
			continue;
		}

		centroid = centroid + sample.origin;
		count++;
	}

	if (count > 0) {
		centroid = centroid * (1.0f / static_cast<float>(count));
	}

	return count;
}

bool IsFightGathering(const PolicyContext &context, Vec3 position, int broadcastTick) {
	int redCount = 0;
	int blueCount = 0;

	for (int client = 1; client <= kMaxPlayers; client++) {
		PlayerSample sample;
		if (!context.GetSnapshots().GetAt(client, broadcastTick, sample) || !sample.alive) {
			continue;
		}

		if (Distance(sample.origin, position) > kFightRadius) {
			continue;
		}

		if (sample.team == kTeamRed) {
			redCount++;
		}
		if (sample.team == kTeamBlue) {
			blueCount++;
		}
	}

	return redCount >= kFightPlayersPerTeam && blueCount >= kFightPlayersPerTeam;
}

}  // namespace director
