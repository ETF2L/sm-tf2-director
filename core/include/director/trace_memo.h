// Copyright 2026 ETF2L Contributors, Dave
//
// The world as the planned rigs trace it: a World over the map's world that
// keeps every answer it passes on, and counts the traces that reach the world
// per director step against the step's budget (PlanTuning::stepTraceBudget).
//
// A static trace (IsStaticTrace in world.h: every hull trace and a
// SolidBrushOnly ray, which meet the world alone) gives the same answer for
// the whole map, so it is kept until the map changes or the table is full: a
// trace asked again (a path stepped again from the last sent pose, a held
// spot checked again by the next director step) costs a lookup instead of a
// trace and gives the same bits. A Visible ray also meets entities that move
// (doors, func_movelinear, toggled func_brush, prop_dynamic), so its answer
// is kept only for the director step it was traced in: the next step asks
// the world again. Answers are kept by the exact bits of the trace's
// arguments, in a table of fixed size allocated at the first step (a
// director without planned rigs never allocates it).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "director/world.h"

namespace director {

// What the traces of the director steps cost so far.
struct TraceMemoStats {
	long steps = 0;            // director steps counted
	long stepsAtBudget = 0;    // steps whose traces reached the budget
	int maxStepTraces = 0;     // the most traces one step passed on
	long passedTraces = 0;     // traces passed on to the world
	long answeredTraces = 0;   // traces answered from the kept ones
};

class TraceMemo : public World {
public:
	// Keeps at most capacity answers; when full, it forgets them all at once
	// and starts over (any answer is the world's, so which are kept changes
	// nothing but the cost). Throws std::invalid_argument for a capacity that
	// is not positive.
	explicit TraceMemo(size_t capacity);

	// A director step of broadcastTick traces world from now on, at most
	// budget of its traces reaching the world: a new tick starts a new count,
	// the same tick (Decide, then StartShot and the plan of one step)
	// continues it. Another world than before forgets the kept answers.
	// Throws std::invalid_argument for a budget that is not positive.
	void BeginStep(const World &world, int broadcastTick, int budget);
	// True if the traces go to world (BeginStep with it since the last Clear).
	bool IsBoundTo(const World &world) const { return world_ == &world; }
	// Forgets the answers, the world and the step (a new map).
	void Clear();

	// The world's answer: the kept one (a Visible one only from this step),
	// else asked and kept. Throws std::logic_error before any BeginStep.
	Trace TraceRay(Vec3 start, Vec3 end, Mask mask) const override;
	Trace TraceHull(Vec3 start, Vec3 end, Vec3 mins, Vec3 maxs, Mask mask) const override;
	// Passed on, not kept and not counted in StepTraces: a leaf lookup, not
	// a trace, which RigBoxFits asks with every hull fit of the planned rigs.
	bool PointOutsideWorld(Vec3 point) const override;

	// The traces of this step that reached the world.
	int StepTraces() const { return stepTraces_; }
	// True once this step's traces reached its budget.
	bool IsSpent() const { return stepTraces_ >= budget_; }
	const TraceMemoStats &Stats() const { return stats_; }
	size_t KeptCount() const { return kept_; }

private:
	// A trace's arguments by their bits: ray or hull and mask, start, end,
	// and the hull's box (zero for a ray), 14 words.
	using Key = std::array<uint32_t, 14>;
	// A slot of the table holds an answer while its generation is the
	// table's: forgetting them all is a new generation. A Visible answer
	// holds only in the step it was traced in (step).
	struct Slot {
		Key key{};
		Trace trace;
		uint32_t generation = 0;
		uint32_t step = 0;
		bool isStatic = true;
	};

	static uint64_t HashOf(const Key &key);
	Trace Answer(const Key &key, Vec3 start, Vec3 end, Vec3 mins, Vec3 maxs, Mask mask, bool isHull) const;
	const World &Bound() const;
	void Forget() const;

	size_t capacity_;
	const World *world_ = nullptr;
	int stepTick_ = 0;
	bool hasStep_ = false;
	int budget_ = 1;
	mutable int stepTraces_ = 0;
	mutable TraceMemoStats stats_;
	// Open addressing with linear probing, at most half full: twice the
	// capacity in slots, a power of two.
	mutable std::vector<Slot> slots_;
	mutable uint32_t generation_ = 1;
	// The step's number, for the Visible answers of the step.
	uint32_t step_ = 0;
	mutable size_t kept_ = 0;
};

}  // namespace director
