// Copyright 2026 ETF2L Contributors, Dave
#include "director/rigs.h"

#include <stdexcept>
#include <string>

#include "director/map.h"
#include "tick_order.h"

namespace director {

int SecondsToRigTicks(float seconds, float tickInterval) {
	return RoundToCeil(seconds / tickInterval);
}

RigSubject ReadRecordedSubject(const Snapshots &snapshots, int client, int tick) {
	RigSubject subject;
	PlayerSample sample;
	subject.present = snapshots.GetInterpolated(client, tick, sample) && sample.team >= kTeamRed;
	if (!subject.present) {
		return subject;
	}

	subject.alive = sample.alive;
	subject.onGround = sample.onGround;
	subject.eye = sample.origin;
	subject.eye.z += kRigViewHeight - 4.0f;
	subject.angles[0] = sample.angles[0];
	subject.angles[1] = sample.angles[1];
	return subject;
}

void Rigs::Clear() {
	for (int rig = 0; rig < kRigCount; rig++) {
		samples_[static_cast<size_t>(rig)].clear();
		states_[static_cast<size_t>(rig)].running = false;
	}
	hasSampled_ = false;
	lastSampleTick_ = 0;
}

bool Rigs::SampleIfDue(int tick, float tickInterval) {
	if (hasSampled_ && tick - lastSampleTick_ < SecondsToRigTicks(kRigSampleSeconds, tickInterval)) {
		return false;
	}

	hasSampled_ = true;
	lastSampleTick_ = tick;
	for (int rig = 0; rig < kRigCount; rig++) {
		Record(rig, tick);
	}
	return true;
}

void Rigs::Record(int rig, int tick) {
	if (rig < 0 || rig >= kRigCount) {
		throw std::logic_error("rig " + std::to_string(rig) + " is not 0 to " + std::to_string(kRigCount - 1));
	}
	RigState &state = states_[static_cast<size_t>(rig)];
	if (!state.running) {
		return;
	}

	RigSample sample;
	sample.tick = tick;
	sample.origin = state.origin;
	sample.look = state.look;
	sample.usable = state.usable;
	sample.jumped = state.jumped;
	sample.jumpCause = state.jumpCause;
	sample.point = rig == kRigPoint ? state.point : kNoPoint;
	detail::InsertInTickOrder(samples_[static_cast<size_t>(rig)], sample);

	state.jumped = false;
	state.jumpCause = RigJump::None;
}

bool Rigs::GetAt(int rig, int tick, RigSample &sample) const {
	if (rig < 0 || rig >= kRigCount) {
		return false;
	}

	const Samples &samples = samples_[static_cast<size_t>(rig)];
	int index = detail::FirstIndexAtOrAfter(samples, tick + 1) - 1;
	if (index < 0) {
		return false;
	}
	sample = samples[static_cast<size_t>(index)];
	return true;
}

bool Rigs::IsSteadyBetween(int rig, int fromTick, int toTick) const {
	RigSample first;
	if (!GetAt(rig, fromTick, first) || !first.usable) {
		return false;
	}

	const Samples &samples = samples_[static_cast<size_t>(rig)];
	for (size_t index = static_cast<size_t>(detail::FirstIndexAtOrAfter(samples, fromTick + 1)); index < samples.size();
	     index++) {
		const RigSample &sample = samples[index];
		if (sample.tick > toTick) {
			break;
		}
		if (!sample.usable || sample.jumped) {
			return false;
		}
	}
	return true;
}

int Rigs::SteadyUntil(int rig, int fromTick, int toTick) const {
	RigSample first;
	if (!GetAt(rig, fromTick, first) || !first.usable) {
		return 0;
	}

	const Samples &samples = samples_[static_cast<size_t>(rig)];
	int steadyUntil = toTick;
	for (size_t index = static_cast<size_t>(detail::FirstIndexAtOrAfter(samples, fromTick + 1)); index < samples.size();
	     index++) {
		const RigSample &sample = samples[index];
		if (sample.tick > toTick) {
			break;
		}
		if (!sample.usable || sample.jumped) {
			steadyUntil = sample.tick;
			break;
		}
	}
	return steadyUntil;
}

bool Rigs::GetAfter(int rig, int tick, RigSample &sample) const {
	if (rig < 0 || rig >= kRigCount) {
		return false;
	}

	const Samples &samples = samples_[static_cast<size_t>(rig)];
	size_t index = static_cast<size_t>(detail::FirstIndexAtOrAfter(samples, tick + 1));
	if (index >= samples.size()) {
		return false;
	}
	sample = samples[index];
	return true;
}

int Rigs::LookSteadyUntil(int rig, int fromTick, int toTick, int point) const {
	RigSample first;
	if (!GetAt(rig, fromTick, first) || (point != kNoPoint && first.point != point)) {
		return 0;
	}

	// A gap in the samples longer than this: the rig stopped in between.
	constexpr int kGapSamples = 3;
	const Samples &samples = samples_[static_cast<size_t>(rig)];
	int previousTick = first.tick;
	int gapTicks = 0;
	for (size_t index = static_cast<size_t>(detail::FirstIndexAtOrAfter(samples, fromTick + 1)); index < samples.size();
	     index++) {
		const RigSample &sample = samples[index];
		if (sample.tick > toTick) {
			break;
		}
		if (gapTicks == 0) {
			gapTicks = (sample.tick - previousTick) * kGapSamples;
		}
		bool newLook = sample.jumped && sample.jumpCause != RigJump::Blocked;
		bool otherPoint = point != kNoPoint && sample.point != point;
		if (newLook || otherPoint || sample.tick - previousTick > gapTicks) {
			return sample.tick;
		}
		previousTick = sample.tick;
	}
	// No samples up to toTick: the rig stopped after its last one.
	int sampleTicks = gapTicks > 0 ? gapTicks / kGapSamples : 0;
	if (sampleTicks > 0 && toTick - previousTick > 2 * sampleTicks) {
		return previousTick;
	}
	return toTick;
}

void Rigs::Prune(int tick) {
	for (Samples &samples : samples_) {
		int keepFrom = detail::FirstIndexAtOrAfter(samples, tick) - 1;
		if (keepFrom <= 0) {
			continue;
		}
		samples.erase(samples.begin(), samples.begin() + keepFrom);
	}
}

int Rigs::SampleCount(int rig) const {
	if (rig < 0 || rig >= kRigCount) {
		return 0;
	}
	return static_cast<int>(samples_[static_cast<size_t>(rig)].size());
}

}  // namespace director
