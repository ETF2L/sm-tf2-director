// Copyright 2026 ETF2L Contributors, Dave
#include "director/policy.h"

#include <algorithm>
#include <cstdint>

#include "director/policy_context.h"
#include "director/policy_overviews.h"
#include "director/policy_scoring.h"
#include "director/policy_shot_modes.h"

namespace director {

namespace {

// True once a fixed camera has been on air longer than viewers enjoy a still
// picture.
bool IsStaleStaticView(const PolicyContext &context, const PolicyInput &input) {
	return input.hasCurrent && input.currentKind == ShotKind::Fixed &&
	       input.broadcastTick - input.currentStartTick >= context.Ticks(kStaticShotLimitSeconds);
}

// The same event from the wide rig, when it stays steady for the shot.
void ReframeOnWideRig(const PolicyContext &context, const PolicyInput &input, Candidate &candidate) {
	if (!IsRigSteadyFor(context, kRigWide, input.broadcastTick, candidate.duration, candidate.duration)) {
		return;
	}

	candidate.SetRig(kRigWide, 0, candidate.duration, candidate.score, candidate.eventTick, candidate.reason);
}

// Fillers yield to any forced shot. A forced shot yields to a higher priority
// at once, and to an equal or lower one only after both protection periods.
bool MayInterrupt(const PolicyContext &context, const PolicyInput &input, float score) {
	if (!input.hasCurrent || input.currentEventTick == 0 || input.broadcastTick >= input.currentEndTick) {
		return true;
	}

	if (score > input.currentScore) {
		return true;
	}

	int eventProtectedUntil = input.currentEventTick + context.Ticks(kPostEventProtectSeconds);
	int cutProtectedUntil = input.currentStartTick + context.Ticks(kPostCutProtectSeconds);
	return input.broadcastTick >= eventProtectedUntil && input.broadcastTick >= cutProtectedUntil;
}

// True if a push shot is on air and forced is a capture's shot: a capture
// never cuts a push.
bool IsCaptureDuringPush(const PolicyInput &input, const Candidate &forced) {
	bool isPushOnAir = input.hasCurrent && input.currentKind == ShotKind::Rig && IsPlannedRig(input.currentRig) &&
	                   PlannedRigTypeOf(input.currentRig) == PlannedRigType::Push;
	return isPushOnAir && forced.score == kPriorityCapture;
}

// A player on a streak keeps the camera: a kill by someone else does not take
// it from a first person kill shot whose player frags again right after it.
bool StaysWithStreak(const PolicyContext &context, const PolicyInput &input, const Candidate &forced) {
	if (!input.hasCurrent || input.currentKind != ShotKind::FirstPerson || input.currentEventTick == 0 ||
	    forced.score > kPriorityKill || forced.target == input.currentTarget) {
		return false;
	}

	const Timeline &timeline = context.GetTimeline();
	int until = forced.eventTick + context.Ticks(kStreakSeconds);
	for (int index = timeline.FirstIndexAtOrAfter(forced.eventTick); index < timeline.Length(); index++) {
		const Fact &fact = timeline.Get(index);
		if (fact.tick > until) {
			break;
		}
		if (fact.kind == FactKind::Kill && fact.actor == input.currentTarget) {
			return true;
		}
	}

	return false;
}

bool IsCurrentView(const PolicyInput &input, const Candidate &candidate) {
	bool sameScene = !IsPlannedRig(candidate.rig) ||
	                 (candidate.target == input.currentTarget && candidate.scene.key == input.currentSceneKey);
	return input.hasCurrent && sameScene &&
	       candidate.SameView(input.currentKind, input.currentTarget, input.currentCamera, input.currentRig,
	                          input.currentPosition);
}

bool HasBeenDeadFor(const PolicyContext &context, int client, int tick, float seconds) {
	const Snapshots &snapshots = context.GetSnapshots();
	PlayerSample now;
	PlayerSample before;
	return client > 0 && client <= kMaxPlayers && snapshots.GetAt(client, tick, now) && !now.alive &&
	       snapshots.GetAt(client, tick - context.Ticks(seconds), before) && !before.alive;
}

// True once the player the current shot is about has been dead longer than
// the grace, or the rig on air lost its view.
bool IsCurrentSubjectGone(const PolicyContext &context, const PolicyInput &input) {
	int tick = input.broadcastTick;

	switch (input.currentKind) {
		case ShotKind::FirstPerson:
		case ShotKind::Chase:
			return HasBeenDeadFor(context, input.currentTarget, tick, kDeathGraceSeconds);
		case ShotKind::Rig: {
			// The rig is known ahead of the broadcast tick: leave before it
			// jumps or loses its view, not after. A rollout's end is the end
			// of its fixed length, no loss of view: it is shown up to there.
			int ahead = tick + context.Ticks(kRigLeaveAheadSeconds);
			bool isRollout = IsPlannedRig(input.currentRig) &&
			                 PlannedRigTypeOf(input.currentRig) == PlannedRigType::Rollout;
			if (isRollout) {
				ahead = std::min(ahead, input.currentEndTick);
			}
			if (!context.RigSteadyBetween(input.currentRig, tick, ahead)) {
				return true;
			}
			// A team's rollout or push goes on with its group when the medic dies.
			bool showsTeam = IsPlannedRig(input.currentRig) &&
			                 (PlannedRigTypeOf(input.currentRig) == PlannedRigType::Rollout ||
			                  PlannedRigTypeOf(input.currentRig) == PlannedRigType::Push);
			return input.currentTarget != 0 && !showsTeam &&
			       HasBeenDeadFor(context, input.currentTarget, tick, kRigDeathGraceSeconds);
		}
		case ShotKind::Fixed:
			return input.currentTarget != 0 && HasBeenDeadFor(context, input.currentTarget, tick, kDeathGraceSeconds);
	}

	return false;
}

// The current view as a candidate that lasts until untilTick.
void HoldCurrentView(const PolicyContext &context, const PolicyInput &input, int untilTick, Candidate &candidate) {
	float duration = context.SecondsAhead(untilTick, input.broadcastTick);

	if (input.currentKind == ShotKind::Fixed && input.currentCamera == kComputedCamera) {
		candidate.SetComputedCamera(input.currentPosition, input.currentAngles, input.currentTarget, duration,
		                            input.currentScore, 0, "hold");
		return;
	}

	if (input.currentKind == ShotKind::Fixed) {
		candidate.SetCamera(input.currentCamera, input.currentTarget, duration, input.currentScore, 0, "hold");
		return;
	}

	if (input.currentKind == ShotKind::Rig) {
		candidate.SetRig(input.currentRig, input.currentTarget, duration, input.currentScore, 0, "hold");
		return;
	}

	candidate.SetPlayer(input.currentKind, input.currentTarget, 0, duration, input.currentScore, 0, "hold");
}

// True if a forced fact with a higher priority than chosen becomes due before
// chosen's cut protection would end, so cutting to chosen now would only be
// torn down again. higher receives it, framed from the broadcast tick on.
bool FindHigherPriorityDueSoon(const PolicyContext &context, const PolicyInput &input, const Candidate &chosen,
                               Candidate &higher) {
	const Timeline &timeline = context.GetTimeline();
	int horizon = input.broadcastTick + context.Ticks(kPostCutProtectSeconds);

	for (int index = timeline.FirstIndexAtOrAfter(chosen.eventTick + 1); index < timeline.Length(); index++) {
		const Fact &fact = timeline.Get(index);
		if (fact.tick - MaxLeadTicks(input) > horizon) {
			break;
		}
		if (CutTickFor(fact, input) > horizon) {
			continue;
		}

		if (BuildForcedCandidate(context, fact, input.broadcastTick, input, higher) && higher.score > chosen.score) {
			return true;
		}
	}

	return false;
}

bool IsRolloutSecondHalf(const Candidate &candidate) {
	return candidate.rig == PlannedRigIndex(PlannedRigType::Rollout) && candidate.scene.key % 2 == 1;
}

// The planned shots that follow an earlier one and are no fact of their own
// (the rollout's second half, the push after an uber): the facts the policy
// has not shown stay ahead of them.
bool IsPlannedFollowUp(const Candidate &candidate) {
	bool isPush = candidate.rig == PlannedRigIndex(PlannedRigType::Push);
	return IsRolloutSecondHalf(candidate) || isPush;
}

bool IsCurrentWide(const PolicyInput &input) {
	return input.currentKind == ShotKind::Fixed || (input.currentKind == ShotKind::Rig && IsWorldRig(input.currentRig));
}

}  // namespace

int CutTickFor(const Fact &fact, const PolicyInput &input) {
	if (fact.kind == FactKind::RoundStart && input.roundStartDelayTicks > 0) {
		return fact.tick + input.roundStartDelayTicks;
	}
	if (fact.kind != FactKind::Kill && fact.kind != FactKind::MedicDeath) {
		return fact.tick - input.leadTicks;
	}

	// SourcePawn's int arithmetic wraps; unsigned arithmetic does the same here.
	uint32_t mixed = static_cast<uint32_t>(fact.tick) * 7919u + static_cast<uint32_t>(fact.actor) * 104729u +
	                 static_cast<uint32_t>(fact.affected) * 1299709u;
	int hash = static_cast<int>(mixed & 0x7fffffffu);
	float share = static_cast<float>(hash % 1000) / 999.0f;
	float factor = kLeadFactorMin + (kLeadFactorMax - kLeadFactorMin) * share;
	return fact.tick - RoundToNearest(static_cast<float>(input.leadTicks) * factor);
}

int MaxLeadTicks(const PolicyInput &input) {
	return RoundToCeil(static_cast<float>(input.leadTicks) * kLeadFactorMax);
}

void Policy::Reset() {
	hasForcedFact_ = false;
	lastForcedFactTick_ = 0;
	historyCount_ = 0;
	firstPersonStreak_ = 0;
	lastWideTick_ = 0;
	rolloutShownLiveTick_ = 0;
	pushShownKey_ = 0;
}

void Policy::NoteForcedFact(int eventTick) {
	hasForcedFact_ = true;
	lastForcedFactTick_ = eventTick;
}

int Policy::FirstUnforcedFactIndex(const Timeline &timeline) const {
	return hasForcedFact_ ? timeline.FirstIndexAtOrAfter(lastForcedFactTick_ + 1) : 0;
}

void Policy::NoteShot(const Candidate &candidate, int tick, bool extend) {
	if (extend) {
		return;
	}

	for (size_t index = kShotHistoryLength - 1; index > 0; index--) {
		history_[index] = history_[index - 1];
	}
	history_[0].tick = tick;
	history_[0].kind = candidate.kind;
	history_[0].target = candidate.target;
	history_[0].rig = candidate.rig;
	if (historyCount_ < kShotHistoryLength) {
		historyCount_++;
	}

	if (IsRolloutSecondHalf(candidate)) {
		rolloutShownLiveTick_ = static_cast<int>(candidate.scene.key / 2);
	}
	if (candidate.rig == PlannedRigIndex(PlannedRigType::Push)) {
		pushShownKey_ = candidate.scene.key;
	}
	firstPersonStreak_ = candidate.kind == ShotKind::FirstPerson ? firstPersonStreak_ + 1 : 0;
	if (IsWideShot(candidate)) {
		lastWideTick_ = tick;
	}
}

Decision Policy::Decide(Director &director, const World &world, const PolicyInput &input, Candidate &next) {
	PolicyContext context(director, world, input.broadcastTick);
	bool subjectGone = input.hasCurrent && IsCurrentSubjectGone(context, input);

	Decision forcedDecision = Decision::Keep;
	if (DecideForced(context, input, subjectGone, next, forcedDecision)) {
		return forcedDecision;
	}

	Candidate opener;
	if (!subjectGone && FindFightOpener(context, input, opener)) {
		next = opener;
		return Decision::Cut;
	}

	if (input.hasCurrent && input.broadcastTick < input.currentEndTick && !subjectGone) {
		return Decision::Keep;
	}

	// A new filler that would be interrupted by a forced cut within a minimum
	// shot is not worth the cut: hold the current view until then instead. A
	// view whose subject is gone is held only briefly.
	int holdLimit = subjectGone ? context.Ticks(kGoneHoldSeconds) : input.minShotTicks;
	bool mayHold = input.hasCurrent && !(subjectGone && input.currentKind == ShotKind::Rig) &&
	               !IsStaleStaticView(context, input);
	int nextForcedCut = NextForcedCutTick(context, input);
	bool forcedSoon = nextForcedCut != 0 && nextForcedCut - input.broadcastTick < input.minShotTicks;
	if (mayHold && nextForcedCut != 0 && nextForcedCut - input.broadcastTick < holdLimit) {
		HoldCurrentView(context, input, nextForcedCut, next);
		return Decision::Extend;
	}

	// A view that has to end this close to a forced cut gives way to that
	// forced shot early rather than to a filler that would last a second.
	Candidate early;
	if (subjectGone && forcedSoon && BuildNextForcedEarly(context, input, early)) {
		if (!IsPlannedFollowUp(early)) {
			NoteForcedFact(early.eventTick);
		}
		next = early;
		return IsCurrentView(input, early) ? Decision::Extend : Decision::Cut;
	}

	Candidate filler;
	if (!FindFillerCandidate(context, input, nextForcedCut, filler)) {
		return Decision::Keep;
	}

	next = filler;
	return IsCurrentView(input, filler) ? Decision::Extend : Decision::Cut;
}

Shot Policy::CandidateToShot(const Director &director, const Candidate &candidate) {
	Shot shot;
	switch (candidate.kind) {
		case ShotKind::FirstPerson:
			shot.SetFirstPerson(candidate.target, candidate.duration, candidate.reason);
			break;
		case ShotKind::Chase:
			shot.SetChase(candidate.target, candidate.target2, candidate.duration, candidate.reason);
			break;
		case ShotKind::Rig:
			shot.SetRig(candidate.rig, candidate.target, candidate.duration, candidate.reason);
			break;
		case ShotKind::Fixed: {
			if (candidate.camera == kComputedCamera) {
				shot.SetFixed(candidate.position, candidate.angles, kComputedFov, candidate.target, candidate.duration,
				              candidate.reason);
				break;
			}

			// Cameras_Get leaves the camera zeroed for an index it does not
			// have; the policy never makes one.
			MapCamera camera;
			camera.fov = 0.0f;
			director.GetCameras().Get(candidate.camera, camera);
			shot.SetFixed(camera.origin, camera.angles, camera.fov, candidate.target, candidate.duration,
			              candidate.reason);
			break;
		}
	}
	return shot;
}

// A forced shot that is due: whether it waits, extends the view on air or
// cuts. Returns false when no forced shot is due; decision then is unset.
bool Policy::DecideForced(const PolicyContext &context, const PolicyInput &input, bool subjectGone, Candidate &next,
                          Decision &decision) {
	Candidate forced;
	if (!FindDueForcedCandidate(context, input, subjectGone, forced)) {
		return false;
	}

	bool protectedView = !MayInterrupt(context, input, forced.score) || StaysWithStreak(context, input, forced) ||
	                     IsCaptureDuringPush(input, forced);
	if (protectedView && !subjectGone) {
		decision = Decision::Keep;
		return true;
	}

	// Cutting now would be torn down by a higher priority soon. Wait for it,
	// unless the view on air shows a dead player: then go there early.
	Candidate higher;
	if (FindHigherPriorityDueSoon(context, input, forced, higher)) {
		if (!subjectGone) {
			decision = Decision::Keep;
			return true;
		}
		forced = higher;
	}

	if (!IsPlannedFollowUp(forced)) {
		NoteForcedFact(forced.eventTick);
	}
	if (CurrentWideShotCovers(context, input, forced)) {
		HoldCurrentView(context, input, input.broadcastTick + context.Ticks(forced.duration), next);
		next.score = forced.score;
		next.eventTick = forced.eventTick;
		next.reason = "covered";
		decision = Decision::Extend;
		return true;
	}

	next = forced;
	if (IsCurrentView(input, forced) && IsStaleStaticView(context, input)) {
		ReframeOnWideRig(context, input, next);
	}
	decision = IsCurrentView(input, next) ? Decision::Extend : Decision::Cut;
	return true;
}

// The broadcast tick at which the next forced shot will cut, 0 if none is
// known. Only facts that will make a shot count.
int Policy::NextForcedCutTick(const PolicyContext &context, const PolicyInput &input) const {
	const Timeline &timeline = context.GetTimeline();
	int horizon = input.broadcastTick + input.windowTicks;
	int earliest = 0;

	for (int index = FirstUnforcedFactIndex(timeline); index < timeline.Length(); index++) {
		const Fact &fact = timeline.Get(index);

		// Leads differ per fact, so a later fact may cut earlier; none beyond
		// the longest lead after the earliest cut found can.
		bool pastEarliest = earliest != 0 && fact.tick - MaxLeadTicks(input) > earliest;
		if (fact.tick > horizon || pastEarliest) {
			break;
		}
		if (!IsForcedKind(fact.kind)) {
			continue;
		}

		int cutTick = CutTickFor(fact, input);
		if (cutTick < input.broadcastTick) {
			cutTick = input.broadcastTick;
		}

		Candidate candidate;
		if ((earliest == 0 || cutTick < earliest) && BuildForcedCandidate(context, fact, cutTick, input, candidate)) {
			earliest = cutTick;
		}
	}

	Candidate secondHalf;
	int halfCutTick = 0;
	if (context.Planned() &&
	    BuildRolloutSecondHalf(context, input.broadcastTick, rolloutShownLiveTick_, false, secondHalf, halfCutTick) &&
	    halfCutTick <= horizon) {
		int cutTick = std::max(halfCutTick, input.broadcastTick);
		earliest = earliest == 0 ? cutTick : std::min(earliest, cutTick);
	}

	Candidate push;
	int pushDueTick = 0;
	if (BuildPushAfterUber(context, input, false, pushShownKey_, false, push, pushDueTick) && pushDueTick <= horizon) {
		int cutTick = std::max(pushDueTick, input.broadcastTick);
		earliest = earliest == 0 ? cutTick : std::min(earliest, cutTick);
	}
	if (BuildForcedPush(context, input, pushShownKey_, false, horizon, push, pushDueTick) && pushDueTick <= horizon) {
		int cutTick = std::max(pushDueTick, input.broadcastTick);
		earliest = earliest == 0 ? cutTick : std::min(earliest, cutTick);
	}

	return earliest;
}

// The next forced shot, framed from the broadcast tick on although its cut is
// still ahead: the rollout's second half when its cut comes within a minimum
// shot, else the first forced fact that makes a shot from now. Returns false
// if there is none.
bool Policy::BuildNextForcedEarly(const PolicyContext &context, const PolicyInput &input,
                                  Candidate &candidate) const {
	int halfCutTick = 0;
	if (context.Planned() &&
	    BuildRolloutSecondHalf(context, input.broadcastTick, rolloutShownLiveTick_, false, candidate, halfCutTick) &&
	    halfCutTick - input.broadcastTick < input.minShotTicks) {
		return true;
	}

	const Timeline &timeline = context.GetTimeline();
	int horizon = input.broadcastTick + input.minShotTicks + MaxLeadTicks(input);
	for (int index = FirstUnforcedFactIndex(timeline); index < timeline.Length(); index++) {
		const Fact &fact = timeline.Get(index);
		if (fact.tick > horizon) {
			break;
		}
		if (IsForcedKind(fact.kind) && BuildForcedCandidate(context, fact, input.broadcastTick, input, candidate)) {
			return true;
		}
	}

	return false;
}

// The best forced candidate whose cut time has come and whose event has not
// yet passed out of its tail. Highest priority wins, then the earliest event.
// With planned rigs the rollout's second half and the push shot after the
// uber's shot on air (once it is over, or its subject gone) compete too.
bool Policy::FindDueForcedCandidate(const PolicyContext &context, const PolicyInput &input, bool subjectGone,
                                    Candidate &best) const {
	const Timeline &timeline = context.GetTimeline();
	int broadcastTick = input.broadcastTick;

	bool found = false;
	for (int index = FirstUnforcedFactIndex(timeline); index < timeline.Length(); index++) {
		const Fact &fact = timeline.Get(index);
		if (fact.tick - MaxLeadTicks(input) > broadcastTick) {
			break;
		}
		if (CutTickFor(fact, input) > broadcastTick) {
			continue;
		}

		Candidate candidate;
		if (!BuildForcedCandidate(context, fact, broadcastTick, input, candidate)) {
			continue;
		}

		if (!found || candidate.score > best.score) {
			best = candidate;
			found = true;
		}
	}

	Candidate secondHalf;
	int cutTick = 0;
	if (context.Planned() &&
	    BuildRolloutSecondHalf(context, broadcastTick, rolloutShownLiveTick_, true, secondHalf, cutTick) &&
	    (!found || secondHalf.score > best.score)) {
		best = secondHalf;
		found = true;
	}

	Candidate push;
	int pushDueTick = 0;
	bool isCurrentOver = subjectGone || broadcastTick >= input.currentEndTick;
	if (BuildPushAfterUber(context, input, isCurrentOver, pushShownKey_, true, push, pushDueTick) &&
	    (!found || push.score > best.score)) {
		best = push;
		found = true;
	}
	if (BuildForcedPush(context, input, pushShownKey_, true, broadcastTick, push, pushDueTick) &&
	    (!found || push.score > best.score)) {
		best = push;
		found = true;
	}

	return found;
}

// The best filler. A forced cut known to come at nextForcedCut (0 if none)
// ends it early.
bool Policy::FindFillerCandidate(const PolicyContext &context, const PolicyInput &input, int nextForcedCut,
                                 Candidate &best) const {
	float minShotSeconds = context.SecondsAhead(input.broadcastTick + input.minShotTicks, input.broadcastTick);
	float maxShotSeconds = context.SecondsAhead(input.broadcastTick + input.maxShotTicks, input.broadcastTick);
	float untilForced =
	    nextForcedCut != 0 ? context.SecondsAhead(nextForcedCut, input.broadcastTick) : maxShotSeconds;

	float playerScore = 0.0f;
	int player = FindMostInterestingPlayer(context, input, playerScore);
	bool found = player != 0;
	if (found) {
		bool action = playerScore >= kFillerActionThreshold;
		float score = playerScore < kFillerScoreCap ? playerScore : kFillerScoreCap;
		float wanted = MinFloat(action ? minShotSeconds : maxShotSeconds, untilForced);
		if (wanted < minShotSeconds) {
			wanted = minShotSeconds;
		}
		float duration = DurationWhileAlive(context, player, input.broadcastTick, wanted, kDeathGraceSeconds);
		FramePlayerFiller(context, input, player, duration, score, action ? "action" : "idle", firstPersonStreak_,
		                  best);
	}

	Candidate overview;
	if (FindFightOverview(context, input, minShotSeconds, lastWideTick_, overview) &&
	    (!found || overview.score > best.score)) {
		best = overview;
		found = true;
	}

	Candidate establishing;
	if ((!found || best.score < kFillerActionThreshold) &&
	    FindEstablishingShot(context, input, lastWideTick_, establishing)) {
		best = establishing;
		found = true;
	}

	return found;
}

// The alive player with the highest future score. The current target keeps a
// stickiness bonus so the camera does not hop between near equals, and the
// players of the last few shots lose some, so it does not hop back either.
int Policy::FindMostInterestingPlayer(const PolicyContext &context, const PolicyInput &input,
                                      float &bestScore) const {
	bestScore = 0.0f;

	int best = 0;
	for (int client = 1; client <= kMaxPlayers; client++) {
		if (!context.AliveAt(client, input.broadcastTick)) {
			continue;
		}

		float score = PlayerFutureScore(context.GetTimeline(), context.GetSnapshots(), client, input.broadcastTick,
		                                input.windowTicks);
		bool isCurrent = input.hasCurrent && client == input.currentTarget &&
		                 (input.currentKind == ShotKind::FirstPerson || input.currentKind == ShotKind::Rig);
		if (isCurrent) {
			score *= kFillerStickiness;
		} else if (WasShownRecently(context, client, input.broadcastTick)) {
			score *= kRecentTargetPenalty;
		}

		if (best == 0 || score > bestScore) {
			best = client;
			bestScore = score;
		}
	}

	return best;
}

bool Policy::WasShownRecently(const PolicyContext &context, int client, int broadcastTick) const {
	int since = broadcastTick - context.Ticks(kRecentTargetSeconds);
	for (int index = 0; index < historyCount_; index++) {
		const ShotMemory &memory = history_[static_cast<size_t>(index)];
		if (memory.tick < since) {
			break;
		}
		if (memory.target == client) {
			return true;
		}
	}

	return false;
}

// A wide shot that takes over from a filler on air when a team fight breaks
// out, so viewers see the fight as a whole before its first frags.
bool Policy::FindFightOpener(const PolicyContext &context, const PolicyInput &input, Candidate &candidate) const {
	if (!input.hasCurrent || input.currentEventTick != 0 || IsCurrentWide(input) ||
	    input.broadcastTick - input.currentStartTick < context.Ticks(kPostCutProtectSeconds)) {
		return false;
	}

	// A wide shot that a forced cut would end within a minimum shot is a flash.
	int nextForcedCut = NextForcedCutTick(context, input);
	if (nextForcedCut != 0 && nextForcedCut - input.broadcastTick < input.minShotTicks) {
		return false;
	}

	float minShotSeconds = context.SecondsAhead(input.broadcastTick + input.minShotTicks, input.broadcastTick);
	return FindFightOverview(context, input, minShotSeconds, lastWideTick_, candidate) &&
	       candidate.kind == ShotKind::Rig && candidate.score > input.currentScore;
}

}  // namespace director
