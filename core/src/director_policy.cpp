// Copyright 2026 ETF2L Contributors, Dave
//
// The director's steps that run the policy (etf2l-director.sp's DirectAt and
// the replay's directing phase).
#include "director/director.h"
#include "director/policy.h"

#include <cstdint>
#include <stdexcept>
#include <string>

namespace director {

ShotDecision Director::Decide(int broadcastTick, const World &world) {
	if (settings_.plannedRigs) {
		plannedRigs_.BeginStep(world, broadcastTick);
		WriteSentPoses(broadcastTick, world);
	}
	PolicyInput input = DescribeCurrentShot(broadcastTick);

	ShotDecision decided;
	decided.decision = policy_.Decide(*this, world, input, decided.candidate);
	if (decided.decision == Decision::Keep) {
		return decided;
	}

	decided.shot = Policy::CandidateToShot(*this, decided.candidate);
	return decided;
}

void Director::FinishStep(int broadcastTick, const World &world) {
	if (!settings_.plannedRigs || !plannedRigs_.IsOnAir()) {
		return;
	}
	plannedRigs_.Replan(PlanInputsAt(broadcastTick, world), current_.endTick);
}

Decision Director::DirectAt(int broadcastTick, const World &world) {
	ShotDecision decided = Decide(broadcastTick, world);
	if (decided.decision != Decision::Keep) {
		StartShot(decided.shot, decided.candidate, broadcastTick, decided.decision == Decision::Extend);
	}
	FinishStep(broadcastTick, world);
	return decided.decision;
}

void Director::WriteSentPoses(int broadcastTick, const World &world) {
	if (!plannedRigs_.IsOnAir()) {
		return;
	}
	std::vector<PlanPose> sent;
	plannedRigs_.TakeSentPoses(broadcastTick, plannedRigs_.PlanWorld(world), sent);
	int rig = PlannedRigIndex(plannedRigs_.Scene().type);
	for (const PlanPose &pose : sent) {
		RigSample sample;
		sample.tick = pose.tick;
		sample.origin = pose.origin;
		sample.look = pose.look;
		sample.usable = pose.usable;
		sample.jumped = pose.jumped;
		sample.jumpCause = pose.cause;
		log_.WriteLine(RigLine(pose.tick, rig, sample, kPlannedPosePrecision));
	}
}

int Director::DirectReplay(int firstTick, int lastTick, const World &world) {
	if (firstTick < 0 || lastTick > kMaxLogTick) {
		throw std::invalid_argument("a replay directs ticks 0 to " + std::to_string(kMaxLogTick) + ", not " +
		                            std::to_string(firstTick) + " to " + std::to_string(lastTick));
	}
	int stepTicks = SecondsToTicks(kDirectorIntervalSeconds);
	if (stepTicks <= 0) {
		throw std::logic_error("a director step of " + std::to_string(stepTicks) + " ticks at the tick interval " +
		                       std::to_string(tickInterval_));
	}
	int cuts = 0;
	// The tick counts in 64 bits, so the last step past lastTick cannot overflow.
	for (int64_t tick = firstTick; tick <= lastTick; tick += stepTicks) {
		cuts += DirectAt(static_cast<int>(tick), world) == Decision::Cut ? 1 : 0;
	}
	if (settings_.plannedRigs) {
		WriteSentPoses(lastTick + 1, world);
	}
	return cuts;
}

}  // namespace director
