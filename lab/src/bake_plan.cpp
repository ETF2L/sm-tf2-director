// Copyright 2026 ETF2L Contributors, Dave
#include <algorithm>
#include <array>
#include <optional>
#include <set>
#include <string>

#include "director/plan_tuning.h"
#include "director/planned_scene.h"
#include "director/rigs.h"
#include "lab/demo_bake.h"
#include "lab/error.h"

namespace lab {

namespace {

// A causal rig writes its line when it samples, every half second on the
// replay's 4 tick step: gaps up to this are one move.
constexpr int kCausalPoseGapTicks = 40;
// How far ahead of a cut back to it a rig takes its first pose: well over a
// client's interpolation delay (cl_interp 0.1 s).
constexpr int kPreRollTicks = 33;

// Every rig a shot is on, and with planned rigs every planned rig the replay
// has poses of.
std::vector<int> RigsToBake(const LogFile &replay, bool planned) {
	std::set<int> rigs;
	for (const ShotEntry &shot : replay.shots) {
		if (shot.kind == "rig") {
			rigs.insert(shot.rig);
		}
	}
	for (const RigEntry &pose : replay.rigs) {
		if (planned && director::IsPlannedRig(pose.rig)) {
			rigs.insert(pose.rig);
		}
	}
	return std::vector<int>(rigs.begin(), rigs.end());
}

director::Vec3 ToVec3(const std::array<double, 3> &value) {
	return {static_cast<float>(value[0]), static_cast<float>(value[1]), static_cast<float>(value[2])};
}

// The rig's poses up to lastTick; a rig whose first pose comes later holds
// that pose.
std::vector<RigPose> PosesOf(const LogFile &replay, int rig, int lastTick) {
	std::vector<RigPose> poses;
	std::optional<RigPose> firstLater;
	for (const RigEntry &line : replay.rigs) {
		if (line.rig != rig) {
			continue;
		}
		RigPose pose{line.tick, ToVec3(line.origin), ToVec3(line.look), line.jumped};
		if (line.tick <= lastTick) {
			poses.push_back(pose);
		} else if (!firstLater || line.tick < firstLater->tick) {
			firstLater = pose;
		}
	}
	if (poses.empty() && firstLater) {
		poses.push_back(*firstLater);
	}
	if (poses.empty()) {
		throw LabError("the replay has no poses of rig " + std::to_string(rig));
	}
	return poses;
}

// The plugin's ModeResetTarget: the wide rig's camera (the planned one's
// with planned rigs), else any baked rig's, else the first player.
int ModeResetTarget(const std::map<int, RigEntities> &entities) {
	for (int rig : {director::PlannedRigIndex(director::PlannedRigType::Wide), director::kRigWide}) {
		auto found = entities.find(rig);
		if (found != entities.end()) {
			return found->second.camera;
		}
	}
	return entities.empty() ? 1 : entities.begin()->second.camera;
}

}  // namespace

int FirstTickOf(const LogFile &replay) {
	std::optional<int> first;
	for (const RigEntry &line : replay.rigs) {
		first = std::min(first.value_or(line.tick), line.tick);
	}
	for (const ShotEntry &shot : replay.shots) {
		first = std::min(first.value_or(shot.broadcastTick), shot.broadcastTick);
	}
	if (!first) {
		throw LabError(replay.path + " has neither rig nor shot lines");
	}
	return *first;
}

BakePlan PlanBake(const LogFile &replay, const BakePlanOptions &options) {
	std::vector<ShotEntry> shots;
	for (const ShotEntry &shot : replay.shots) {
		if (shot.broadcastTick <= options.lastTick) {
			shots.push_back(shot);
		}
	}
	std::vector<int> rigs = RigsToBake(replay, options.planned);
	std::map<int, RigEntities> entities = AssignRigEntities(rigs, options.firstEntity);
	director::PlanTuning tuning;

	BakePlan plan;
	for (int rig : rigs) {
		int step = director::IsPlannedRig(rig) ? tuning.poseTicks : kCausalPoseGapTicks;
		plan.rigs.push_back({rig, entities[rig], RigTrack(PosesOf(replay, rig, options.lastTick), step, kPreRollTicks)});
	}
	plan.events = CutEvents(shots, entities, ModeResetTarget(entities));
	plan.follows = FollowSpans(shots);
	plan.shots = static_cast<int>(shots.size());
	return plan;
}

}  // namespace lab
