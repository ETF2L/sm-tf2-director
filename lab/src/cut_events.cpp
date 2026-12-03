// Copyright 2026 ETF2L Contributors, Dave
#include "lab/cut_events.h"

#include <algorithm>
#include <string>

#include "director/planned_scene.h"
#include "director/rigs.h"
#include "lab/error.h"

namespace lab {

namespace {

director::ShotKind ShotKindOfName(const std::string &name) {
	if (name == "first_person") {
		return director::ShotKind::FirstPerson;
	}
	if (name == "chase") {
		return director::ShotKind::Chase;
	}
	if (name == "fixed") {
		return director::ShotKind::Fixed;
	}
	if (name == "rig") {
		return director::ShotKind::Rig;
	}
	throw LabError("a shot line of the unknown kind " + name);
}

std::vector<ShotEntry> ByBroadcastTick(std::vector<ShotEntry> shots) {
	std::stable_sort(shots.begin(), shots.end(),
	                 [](const ShotEntry &a, const ShotEntry &b) { return a.broadcastTick < b.broadcastTick; });
	return shots;
}

// The player a follow rig of the shot rides with, 0 for any other shot.
int FollowSubjectOf(const ShotEntry &shot) {
	if (shot.kind != "rig") {
		return 0;
	}
	if (shot.rig == director::PlannedRigIndex(director::PlannedRigType::Follow)) {
		return shot.target;
	}
	bool isCausalFollowRig = shot.rig > director::kRigWide && shot.rig < director::kRigPoint;
	return isCausalFollowRig ? shot.rig : 0;
}

}  // namespace

director::Shot ShotOfEntry(const ShotEntry &entry) {
	director::Shot shot;
	shot.kind = ShotKindOfName(entry.kind);
	shot.target = entry.target;
	shot.target2 = entry.target2;
	shot.position = {static_cast<float>(entry.position[0]), static_cast<float>(entry.position[1]),
	                 static_cast<float>(entry.position[2])};
	shot.angles = {static_cast<float>(entry.angles[0]), static_cast<float>(entry.angles[1]), 0.0f};
	shot.fov = static_cast<float>(entry.fov);
	shot.rig = entry.rig;
	shot.duration = static_cast<float>(entry.duration);
	shot.reason = entry.reason;
	return shot;
}

std::vector<CutEvent> CutEvents(const std::vector<ShotEntry> &shots, const std::map<int, RigEntities> &rigs,
                                int modeResetTarget) {
	std::vector<CutEvent> events;
	bool afterFixedShot = false;
	for (const ShotEntry &entry : ByBroadcastTick(shots)) {
		director::Shot shot = ShotOfEntry(entry);
		RigEntities entities;
		if (shot.kind == director::ShotKind::Rig) {
			auto found = rigs.find(shot.rig);
			if (found == rigs.end()) {
				throw LabError("the shot at broadcast tick " + std::to_string(entry.broadcastTick) + " is on rig " +
				               std::to_string(shot.rig) + ", which has no entities");
			}
			entities = found->second;
		}
		director::ShotBroadcastList broadcasts;
		int count = director::ShotBroadcasts(shot, afterFixedShot, modeResetTarget, entities.camera, entities.look,
		                                     broadcasts);
		if (count == 0) {
			throw LabError("the shot at broadcast tick " + std::to_string(entry.broadcastTick) + " has no broadcast");
		}
		for (int index = 0; index < count; ++index) {
			events.push_back({entry.broadcastTick, broadcasts[static_cast<size_t>(index)]});
		}
		afterFixedShot = shot.kind == director::ShotKind::Fixed;
	}
	return events;
}

int DemoTickOf(int broadcastTick, const std::vector<FrameTick> &frames) {
	if (frames.empty()) {
		throw LabError("the demo has no packet frame to put an event into");
	}
	auto frame = std::lower_bound(frames.begin(), frames.end(), broadcastTick,
	                              [](const FrameTick &at, int tick) { return at.serverTick < tick; });
	return frame == frames.end() ? frames.back().demoTick : frame->demoTick;
}

std::vector<FollowSpan> FollowSpans(const std::vector<ShotEntry> &shots) {
	std::vector<FollowSpan> spans;
	for (const ShotEntry &shot : ByBroadcastTick(shots)) {
		int subject = FollowSubjectOf(shot);
		spans.push_back({shot.broadcastTick, subject > 0 ? shot.rig : -1, subject});
	}
	return spans;
}

int FollowSubjectAt(const std::vector<FollowSpan> &spans, int rig, int tick) {
	auto after = std::upper_bound(spans.begin(), spans.end(), tick,
	                              [](int at, const FollowSpan &span) { return at < span.fromTick; });
	if (after == spans.begin()) {
		return 0;
	}
	const FollowSpan &onAir = *(after - 1);
	return onAir.rig == rig ? onAir.subject : 0;
}

}  // namespace lab
