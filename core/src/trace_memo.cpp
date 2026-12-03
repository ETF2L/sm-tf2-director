// Copyright 2026 ETF2L Contributors, Dave
#include "director/trace_memo.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

namespace director {

namespace {

uint32_t BitsOf(float value) {
	uint32_t bits = 0;
	std::memcpy(&bits, &value, sizeof(bits));
	return bits;
}

// SplitMix64's finalizer: every bit of the input reaches every bit of the hash.
uint64_t Mix(uint64_t value) {
	value ^= value >> 30;
	value *= 0xbf58476d1ce4e5b9ull;
	value ^= value >> 27;
	value *= 0x94d049bb133111ebull;
	value ^= value >> 31;
	return value;
}

}  // namespace

uint64_t TraceMemo::HashOf(const Key &key) {
	uint64_t hash = 0x9e3779b97f4a7c15ull;
	for (uint32_t word : key) {
		hash = Mix(hash ^ word);
	}
	return hash;
}

TraceMemo::TraceMemo(size_t capacity) : capacity_(capacity) {
	if (capacity == 0) {
		throw std::invalid_argument("a trace memo keeps at least one answer");
	}
}

void TraceMemo::BeginStep(const World &world, int broadcastTick, int budget) {
	if (budget <= 0) {
		throw std::invalid_argument("a director step's trace budget of " + std::to_string(budget) +
		                            " is not positive");
	}
	if (slots_.empty()) {
		size_t slots = 1;
		while (slots < 2 * capacity_) {
			slots *= 2;
		}
		slots_.resize(slots);
	}
	if (world_ != &world) {
		Forget();
		world_ = &world;
	}
	budget_ = budget;
	if (hasStep_ && stepTick_ == broadcastTick) {
		return;
	}
	hasStep_ = true;
	stepTick_ = broadcastTick;
	stepTraces_ = 0;
	step_++;
	stats_.steps++;
}

void TraceMemo::Clear() {
	Forget();
	world_ = nullptr;
	hasStep_ = false;
	stepTraces_ = 0;
}

void TraceMemo::Forget() const {
	kept_ = 0;
	generation_++;
	if (generation_ != 0) {
		return;
	}
	// The generations wrapped: no slot may look current.
	for (Slot &slot : slots_) {
		slot.generation = 0;
	}
	generation_ = 1;
}

const World &TraceMemo::Bound() const {
	if (world_ == nullptr) {
		throw std::logic_error("a trace memo traces only after BeginStep");
	}
	return *world_;
}

Trace TraceMemo::Answer(const Key &key, Vec3 start, Vec3 end, Vec3 mins, Vec3 maxs, Mask mask, bool isHull) const {
	const World &world = Bound();
	size_t slotMask = slots_.size() - 1;
	size_t index = static_cast<size_t>(HashOf(key)) & slotMask;
	bool isStatic = IsStaticTrace(isHull, mask);
	bool isKeptStale = false;
	while (slots_[index].generation == generation_) {
		const Slot &slot = slots_[index];
		if (slot.key == key) {
			if (slot.isStatic || slot.step == step_) {
				stats_.answeredTraces++;
				return slot.trace;
			}
			// A Visible answer of an earlier step: asked anew, kept in its slot.
			isKeptStale = true;
			break;
		}
		index = (index + 1) & slotMask;
	}
	Trace trace = isHull ? world.TraceHull(start, end, mins, maxs, mask) : world.TraceRay(start, end, mask);
	stats_.passedTraces++;
	stepTraces_++;
	stats_.maxStepTraces = std::max(stats_.maxStepTraces, stepTraces_);
	if (stepTraces_ == budget_) {
		stats_.stepsAtBudget++;
	}
	if (isKeptStale) {
		slots_[index] = Slot{key, trace, generation_, step_, isStatic};
		return trace;
	}
	if (kept_ >= capacity_) {
		Forget();
		index = static_cast<size_t>(HashOf(key)) & slotMask;
	}
	slots_[index] = Slot{key, trace, generation_, step_, isStatic};
	kept_++;
	return trace;
}

Trace TraceMemo::TraceRay(Vec3 start, Vec3 end, Mask mask) const {
	Key key{0u,
	        static_cast<uint32_t>(mask),
	        BitsOf(start.x),
	        BitsOf(start.y),
	        BitsOf(start.z),
	        BitsOf(end.x),
	        BitsOf(end.y),
	        BitsOf(end.z),
	        0u,
	        0u,
	        0u,
	        0u,
	        0u,
	        0u};
	return Answer(key, start, end, Vec3{}, Vec3{}, mask, false);
}

Trace TraceMemo::TraceHull(Vec3 start, Vec3 end, Vec3 mins, Vec3 maxs, Mask mask) const {
	Key key{1u,
	        static_cast<uint32_t>(mask),
	        BitsOf(start.x),
	        BitsOf(start.y),
	        BitsOf(start.z),
	        BitsOf(end.x),
	        BitsOf(end.y),
	        BitsOf(end.z),
	        BitsOf(mins.x),
	        BitsOf(mins.y),
	        BitsOf(mins.z),
	        BitsOf(maxs.x),
	        BitsOf(maxs.y),
	        BitsOf(maxs.z)};
	return Answer(key, start, end, mins, maxs, mask, true);
}

bool TraceMemo::PointOutsideWorld(Vec3 point) const {
	return Bound().PointOutsideWorld(point);
}

}  // namespace director
