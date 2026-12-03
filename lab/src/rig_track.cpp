// Copyright 2026 ETF2L Contributors, Dave
#include "lab/rig_track.h"

#include <algorithm>
#include <string>
#include <utility>

#include "lab/error.h"

namespace lab {

namespace {

director::Vec3 Lerp(director::Vec3 from, director::Vec3 to, float share) { return from + (to - from) * share; }

}  // namespace

RigTrack::RigTrack(std::vector<RigPose> poses, int poseStepTicks, int preRollTicks)
    : poses_(std::move(poses)), poseStepTicks_(poseStepTicks), preRollTicks_(preRollTicks) {
	if (poses_.empty()) {
		throw LabError("a rig track needs at least one pose");
	}
	if (poseStepTicks_ <= 0 || preRollTicks_ < 0) {
		throw LabError("a rig track needs a positive pose step and a pre-roll of 0 or more ticks");
	}
	std::stable_sort(poses_.begin(), poses_.end(), [](const RigPose &a, const RigPose &b) { return a.tick < b.tick; });
	for (size_t pose = 1; pose < poses_.size(); ++pose) {
		if (poses_[pose].tick == poses_[pose - 1].tick) {
			throw LabError("a rig track has two poses at tick " + std::to_string(poses_[pose].tick));
		}
		if (IsGapBefore(pose)) {
			teleportTicks_.push_back(PreRollStart(pose));
		} else if (poses_[pose].jumped) {
			teleportTicks_.push_back(poses_[pose].tick);
		}
	}
}

bool RigTrack::IsGapBefore(size_t pose) const { return poses_[pose].tick - poses_[pose - 1].tick > poseStepTicks_; }

int RigTrack::PreRollStart(size_t pose) const {
	return std::max(poses_[pose - 1].tick + 1, poses_[pose].tick - preRollTicks_);
}

RigPlacement RigTrack::At(int tick) const {
	int teleports = static_cast<int>(std::upper_bound(teleportTicks_.begin(), teleportTicks_.end(), tick) -
	                                 teleportTicks_.begin());
	auto after = std::upper_bound(poses_.begin(), poses_.end(), tick,
	                              [](int at, const RigPose &pose) { return at < pose.tick; });
	if (after == poses_.begin()) {
		return {poses_.front().origin, poses_.front().look, teleports};
	}
	const RigPose &before = *(after - 1);
	if (after == poses_.end() || tick == before.tick) {
		return {before.origin, before.look, teleports};
	}
	const RigPose &next = *after;
	size_t nextIndex = static_cast<size_t>(after - poses_.begin());
	if (IsGapBefore(nextIndex)) {
		const RigPose &shown = tick >= PreRollStart(nextIndex) ? next : before;
		return {shown.origin, shown.look, teleports};
	}
	if (next.jumped) {
		return {before.origin, before.look, teleports};
	}
	float share = static_cast<float>(tick - before.tick) / static_cast<float>(next.tick - before.tick);
	return {Lerp(before.origin, next.origin, share), Lerp(before.look, next.look, share), teleports};
}

}  // namespace lab
