// Copyright 2026 ETF2L Contributors, Dave
//
// The cut policy (policy.inc): given the broadcast tick and the shot on air,
// decide whether to keep it, extend it, or cut to something else. Forced
// candidates come from facts about to reach the viewers (kills, ubers, medic
// deaths, captures, round starts) and may interrupt the shot on air; fillers
// are chosen when the shot has run its course or its subject is gone. The
// rules it builds on are in policy_scoring.h, policy_shot_modes.h and
// policy_overviews.h.
//
// The plugin's static state of policy.inc lives in this class.
#pragma once

#include <array>

#include "director/candidates.h"
#include "director/shots.h"
#include "director/timeline.h"

namespace director {

class Director;
class World;
struct PolicyContext;

// The broadcast tick a forced fact's shot cuts at (CutTickFor): kills and
// medic deaths vary their lead per fact, between kLeadFactorMin and
// kLeadFactorMax of the lead time.
int CutTickFor(const Fact &fact, const PolicyInput &input);
// The longest lead a fact may have (MaxLeadTicks).
int MaxLeadTicks(const PolicyInput &input);

class Policy {
public:
	// Policy_Reset.
	void Reset();
	// Policy_NoteShot: tells the policy that a candidate went on air at tick,
	// as a cut or an extend.
	void NoteShot(const Candidate &candidate, int tick, bool extend);
	// Policy_Decide: next receives the candidate unless the decision is Keep.
	Decision Decide(Director &director, const World &world, const PolicyInput &input, Candidate &next);
	// Policy_CandidateToShot: the shot to broadcast for a candidate.
	static Shot CandidateToShot(const Director &director, const Candidate &candidate);

	// Once a forced fact made a shot (HasForcedFact), facts at or before
	// LastForcedFactTick have had their chance at a forced shot; before,
	// every fact still has it, one at tick 0 too.
	bool HasForcedFact() const { return hasForcedFact_; }
	int LastForcedFactTick() const { return lastForcedFactTick_; }
	int FirstPersonStreak() const { return firstPersonStreak_; }
	int LastWideTick() const { return lastWideTick_; }
	int HistoryCount() const { return historyCount_; }
	// The shots cut to, newest first, 0 to HistoryCount() - 1.
	const ShotMemory &History(int index) const { return history_[static_cast<size_t>(index)]; }

private:
	bool DecideForced(const PolicyContext &context, const PolicyInput &input, bool subjectGone, Candidate &next,
	                  Decision &decision);
	int NextForcedCutTick(const PolicyContext &context, const PolicyInput &input) const;
	bool BuildNextForcedEarly(const PolicyContext &context, const PolicyInput &input, Candidate &candidate) const;
	bool FindDueForcedCandidate(const PolicyContext &context, const PolicyInput &input, bool subjectGone,
	                            Candidate &best) const;
	bool FindFillerCandidate(const PolicyContext &context, const PolicyInput &input, int nextForcedCut,
	                         Candidate &best) const;
	int FindMostInterestingPlayer(const PolicyContext &context, const PolicyInput &input, float &bestScore) const;
	bool WasShownRecently(const PolicyContext &context, int client, int broadcastTick) const;
	bool FindFightOpener(const PolicyContext &context, const PolicyInput &input, Candidate &candidate) const;
	// The facts from eventTick back have had their chance at a forced shot.
	void NoteForcedFact(int eventTick);
	// The timeline index of the first fact that still has its chance.
	int FirstUnforcedFactIndex(const Timeline &timeline) const;

	bool hasForcedFact_ = false;
	int lastForcedFactTick_ = 0;
	std::array<ShotMemory, kShotHistoryLength> history_{};
	int historyCount_ = 0;
	int firstPersonStreak_ = 0;
	int lastWideTick_ = 0;
	// With planned rigs: the round whose rollout's second half went on air.
	int rolloutShownLiveTick_ = 0;
	// With planned rigs: the scene key of the push shot that went on air last.
	int64_t pushShownKey_ = 0;
};

}  // namespace director
