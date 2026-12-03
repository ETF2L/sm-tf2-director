// Copyright 2026 ETF2L Contributors, Dave
//
// A world that counts the traces asked of the world below it, for tests of
// what the planned rigs' work costs.
#pragma once

#include "director/world.h"

namespace test {

class CountingWorld : public director::World {
public:
	explicit CountingWorld(const director::World &inner) : inner_(inner) {}

	director::Trace TraceRay(director::Vec3 start, director::Vec3 end, director::Mask mask) const override {
		traces++;
		return inner_.TraceRay(start, end, mask);
	}
	director::Trace TraceHull(director::Vec3 start, director::Vec3 end, director::Vec3 mins, director::Vec3 maxs,
	                          director::Mask mask) const override {
		traces++;
		return inner_.TraceHull(start, end, mins, maxs, mask);
	}
	bool PointOutsideWorld(director::Vec3 point) const override { return inner_.PointOutsideWorld(point); }

	mutable long traces = 0;

private:
	const director::World &inner_;
};

}  // namespace test
