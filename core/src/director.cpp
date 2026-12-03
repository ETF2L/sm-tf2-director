// Copyright 2026 ETF2L Contributors, Dave
#include "director/director.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace director {

Director::Director(const MapInfo &map, const Settings &settings)
    : map_(map), objective_(map_), cameras_(map_) {
	SetSettings(settings);
	ForgetCurrentShot();
	policy_.Reset();
}

void Director::SetSettings(const Settings &settings) {
	plannedRigs_.SetMaxFlight(settings.rigMaxFlight);
	settings_ = settings;
}

void Director::SetMap(const MapInfo &map) {
	bool samePoints = std::equal(map.points.begin(), map.points.end(), map_.points.begin(), map_.points.end(),
	                             [](const ControlPoint &a, const ControlPoint &b) { return a.position == b.position; });
	map_ = map;
	cameras_ = Cameras(map_);
	objective_.SetPoints(map_);
	if (!samePoints) {
		plannedRigs_.ForgetChokes();
	}
}

void Director::SetTickInterval(float tickInterval) {
	if (!std::isfinite(tickInterval) || tickInterval <= 0.0f) {
		throw std::invalid_argument("the tick interval must be a positive number of seconds, not " +
		                            std::to_string(tickInterval));
	}
	tickInterval_ = tickInterval;
}

void Director::ResetStores() {
	timeline_.Clear();
	snapshots_.Clear();
	objective_.Clear();
	rigs_.Clear();
	plannedRigs_.Reset();
	ForgetCurrentShot();
	policy_.Reset();
}

void Director::ForgetCurrentShot() {
	current_.shot.Reset();
	current_.has = false;
	current_.startTick = 0;
	current_.endTick = 0;
	current_.eventTick = 0;
	current_.camera = kNoCamera;
	current_.score = 0.0f;
	current_.plannedRig = kNoRig;
	current_.scene = PlannedScene{};
	plannedRigs_.Stop();
}

void Director::PruneHistory(int broadcastTick) {
	int forgetBeforeTick = broadcastTick - SecondsToTicks(kHistoryBehindBroadcastSeconds);
	timeline_.Prune(forgetBeforeTick);
	snapshots_.Prune(forgetBeforeTick);
	objective_.Prune(forgetBeforeTick);
	rigs_.Prune(forgetBeforeTick);
}

bool Director::LoadTimeline(const std::string &path, ReplayInfo &info) {
	ResetStores();
	if (!LoadReplayFile(path, info, ReplayStores{timeline_, snapshots_, objective_})) {
		return false;
	}
	bool isTruncationOfOwn = FormatPawnFloat(info.tickInterval, 6) == FormatPawnFloat(tickInterval_, 6);
	if (info.tickInterval > 0.0f && !isTruncationOfOwn) {
		tickInterval_ = info.tickInterval;
	}
	broadcastDelay_ = info.delay;
	return true;
}

PolicyInput Director::DescribeCurrentShot(int broadcastTick) const {
	PolicyInput input;
	input.broadcastTick = broadcastTick;
	input.leadTicks = SecondsToTicks(settings_.leadTime);
	input.minShotTicks = SecondsToTicks(settings_.minShot);
	input.maxShotTicks = SecondsToTicks(settings_.maxShot);
	input.windowTicks = SecondsToTicks(settings_.maxShot);
	input.useMapCameras = settings_.mapCameras;
	input.captureRadius = settings_.captureRadius;
	input.capturePushPlayers = settings_.capturePush;
	input.hasCurrent = current_.has;
	input.currentKind = current_.shot.kind;
	input.currentTarget = current_.shot.target;
	input.currentCamera = current_.camera;
	input.currentRig = current_.shot.rig;
	input.currentPosition = current_.shot.position;
	input.currentAngles = current_.shot.angles;
	input.currentScore = current_.score;
	input.currentStartTick = current_.startTick;
	input.currentEndTick = current_.endTick;
	input.currentEventTick = current_.eventTick;
	input.currentSceneKey = current_.scene.key;
	if (settings_.plannedRigs) {
		input.roundStartDelayTicks = SecondsToTicks(plannedRigs_.Tuning().rolloutCutDelaySeconds);
	}
	return input;
}

void Director::StartShot(const Shot &shot, const Candidate &candidate, int broadcastTick, bool extend) {
	current_.shot = shot;
	current_.has = true;
	current_.camera = candidate.camera;
	current_.score = candidate.score;
	current_.eventTick = candidate.eventTick;
	current_.endTick = broadcastTick + SecondsToTicks(shot.duration);
	if (!extend) {
		current_.startTick = broadcastTick;
	}
	policy_.NoteShot(candidate, broadcastTick, extend);

	PlannedScene scene;
	int plannedRig = PlannedRigOf(candidate, broadcastTick, scene);
	if (extend && plannedRig != kNoRig && plannedRig == current_.plannedRig) {
		scene = current_.scene;
	}
	current_.plannedRig = plannedRig;
	current_.scene = scene;
	if (plannedRig == kNoRig) {
		plannedRigs_.Stop();
		log_.WriteShot(shot, serverTick_, broadcastTick, candidate.score, candidate.eventTick, candidate.camera, extend);
		return;
	}

	plannedRigs_.Begin(scene, broadcastTick);
	Shot planned = shot;
	planned.rig = plannedRig;
	log_.WriteShot(planned, serverTick_, broadcastTick, candidate.score, candidate.eventTick, candidate.camera, extend);
}

PlanInputs Director::PlanInputsAt(int broadcastTick, const World &world) const {
	float lookahead = broadcastDelay_ > 0.0f ? broadcastDelay_ : plannedRigs_.Tuning().offlineLookaheadSeconds;
	return PlanInputs{snapshots_,
	                  timeline_,
	                  objective_,
	                  rigs_,
	                  plannedRigs_.PlanWorld(world),
	                  tickInterval_,
	                  broadcastTick,
	                  broadcastTick + SecondsToTicks(lookahead),
	                  settings_.captureRadius,
	                  plannedRigs_.Traces(world),
	                  plannedRigs_.PlanningSpace(),
	                  plannedRigs_.PlanningChokes()};
}

int Director::PlannedRigOf(const Candidate &candidate, int broadcastTick, PlannedScene &scene) const {
	scene = PlannedScene{};
	if (!settings_.plannedRigs || candidate.kind != ShotKind::Rig) {
		return kNoRig;
	}
	if (IsPlannedRig(candidate.rig)) {
		scene = candidate.scene;
		return candidate.rig;
	}
	if (candidate.rig == kRigWide) {
		scene.type = PlannedRigType::Wide;
	} else if (candidate.rig == kRigPoint) {
		scene.type = PlannedRigType::Point;
		RigSample sample;
		scene.point = rigs_.GetAt(kRigPoint, broadcastTick, sample) ? sample.point : kNoPoint;
	} else {
		scene.type = PlannedRigType::Follow;
		scene.subject = candidate.rig;
	}
	return PlannedRigIndex(scene.type);
}

}  // namespace director
