// Copyright 2026 ETF2L Contributors, Dave
//
// A world of axis aligned solid boxes inside a closed room, for tests of
// what walls do to the planned rigs: rays and swept boxes stop at the first
// box they meet (a slab test against each box grown by the swept box).
#pragma once

#include <algorithm>
#include <vector>

#include "director/world.h"

namespace test {

class BoxWorld : public director::World {
public:
	struct Box {
		director::Vec3 mins;
		director::Vec3 maxs;
	};

	// The room: everything outside it is outside the world.
	BoxWorld(director::Vec3 roomMins, director::Vec3 roomMaxs) : roomMins_(roomMins), roomMaxs_(roomMaxs) {}

	void AddBox(director::Vec3 mins, director::Vec3 maxs) { boxes_.push_back({mins, maxs}); }

	director::Trace TraceRay(director::Vec3 start, director::Vec3 end, director::Mask) const override {
		return Sweep(start, end, {0.0f, 0.0f, 0.0f});
	}
	director::Trace TraceHull(director::Vec3 start, director::Vec3 end, director::Vec3, director::Vec3 maxs,
	                          director::Mask) const override {
		return Sweep(start, end, maxs);
	}
	bool PointOutsideWorld(director::Vec3 point) const override {
		for (int axis = 0; axis < 3; axis++) {
			if (point[axis] < roomMins_[axis] || point[axis] > roomMaxs_[axis]) {
				return true;
			}
		}
		return false;
	}

private:
	// The fraction at which the segment enters the box grown by extent, and
	// the normal of the side it enters through; false if it never does.
	static bool Enter(const Box &box, director::Vec3 start, director::Vec3 end, director::Vec3 extent, float &fraction,
	                  director::Vec3 &normal) {
		float enter = -1.0f, leave = 1.0f;
		int enterAxis = -1;
		float enterSign = 0.0f;
		for (int axis = 0; axis < 3; axis++) {
			float low = box.mins[axis] - extent[axis], high = box.maxs[axis] + extent[axis];
			float from = start[axis], delta = end[axis] - start[axis];
			if (delta == 0.0f) {
				if (from <= low || from >= high) {
					return false;
				}
				continue;
			}
			float t0 = (low - from) / delta, t1 = (high - from) / delta;
			float sign = -1.0f;
			if (t0 > t1) {
				std::swap(t0, t1);
				sign = 1.0f;
			}
			if (t0 > enter) {
				enter = t0;
				enterAxis = axis;
				enterSign = sign;
			}
			leave = std::min(leave, t1);
		}
		if (enter > leave || leave <= 0.0f || enter >= 1.0f) {
			return false;
		}
		fraction = std::max(0.0f, enter);
		normal = director::Vec3{};
		if (enterAxis >= 0 && enter >= 0.0f) {
			normal[enterAxis] = enterSign;
		}
		return true;
	}

	director::Trace Sweep(director::Vec3 start, director::Vec3 end, director::Vec3 extent) const {
		director::Trace trace;
		trace.end = end;
		std::vector<Box> solids = boxes_;
		// The room's walls: six thick boxes around it.
		constexpr float kThick = 1000.0f;
		director::Vec3 a = roomMins_, b = roomMaxs_;
		solids.push_back({{a.x - kThick, a.y - kThick, a.z - kThick}, {a.x, b.y + kThick, b.z + kThick}});
		solids.push_back({{b.x, a.y - kThick, a.z - kThick}, {b.x + kThick, b.y + kThick, b.z + kThick}});
		solids.push_back({{a.x - kThick, a.y - kThick, a.z - kThick}, {b.x + kThick, a.y, b.z + kThick}});
		solids.push_back({{a.x - kThick, b.y, a.z - kThick}, {b.x + kThick, b.y + kThick, b.z + kThick}});
		solids.push_back({{a.x - kThick, a.y - kThick, a.z - kThick}, {b.x + kThick, b.y + kThick, a.z}});
		solids.push_back({{a.x - kThick, a.y - kThick, b.z}, {b.x + kThick, b.y + kThick, b.z + kThick}});
		for (const Box &box : solids) {
			float fraction;
			director::Vec3 normal;
			if (!Enter(box, start, end, extent, fraction, normal) || fraction >= trace.fraction) {
				continue;
			}
			trace.hit = true;
			trace.fraction = fraction;
			trace.normal = normal;
		}
		if (trace.hit) {
			// Stop a little before the wall, as the engine's traces do.
			float length = director::Length(end - start);
			float back = length > 0.0f ? std::max(0.0f, trace.fraction - 0.1f / length) : 0.0f;
			trace.end = start + (end - start) * back;
		}
		return trace;
	}

	director::Vec3 roomMins_;
	director::Vec3 roomMaxs_;
	std::vector<Box> boxes_;
};

}  // namespace test
