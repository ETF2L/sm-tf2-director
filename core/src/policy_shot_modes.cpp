// Copyright 2026 ETF2L Contributors, Dave
#include "director/policy_shot_modes.h"

#include <algorithm>
#include <cmath>

#include "director/policy_context.h"
#include "director/policy_overviews.h"
#include "director/rig_programs.h"

namespace director {

namespace {

// True when the defenders own no other point, so the capture ends the round.
// A single point map (KOTH) has no last point.
bool IsDefendersLastPoint(const PolicyContext &context, const Fact &fact) {
	// Objective_PointCount(): the map's points, which do not change.
	int count = context.GetObjective().PointCount();
	if (count < 2) {
		return false;
	}

	ObjectiveSample objective;
	if (!context.GetObjective().GetAt(fact.tick, objective)) {
		return false;
	}

	for (int index = 0; index < count && index < kMaxControlPoints; index++) {
		bool isOtherPoint = index != fact.point;
		bool ownedByDefenders = objective.owners[index] != 0 && objective.owners[index] != fact.team;
		if (isOtherPoint && ownedByDefenders) {
			return false;
		}
	}

	return true;
}

// Alive players of the two teams within radius of position at tick, split
// into the capturing team and its opponents.
void CountCapturePlayers(const PolicyContext &context, Vec3 position, float radius, int capturingTeam, int tick,
                         int &attackers, int &defenders) {
	attackers = 0;
	defenders = 0;

	for (int client = 1; client <= kMaxPlayers; client++) {
		PlayerSample sample;
		if (!context.GetSnapshots().GetAt(client, tick, sample) || !sample.alive) {
			continue;
		}

		bool playsTheGame = sample.team == kTeamRed || sample.team == kTeamBlue;
		if (!playsTheGame || Distance(sample.origin, position) > radius) {
			continue;
		}

		if (sample.team == capturingTeam) {
			attackers++;
		} else {
			defenders++;
		}
	}
}

}  // namespace

bool IsForcedKind(FactKind kind) {
	return kind == FactKind::Kill || kind == FactKind::UberDeploy || kind == FactKind::MedicDeath ||
	       kind == FactKind::CapStart || kind == FactKind::CapBlocked || kind == FactKind::Captured ||
	       kind == FactKind::RoundStart;
}

bool BuildForcedCandidate(const PolicyContext &context, const Fact &fact, int broadcastTick, const PolicyInput &input,
                          Candidate &candidate) {
	bool useMapCameras = input.useMapCameras;
	float untilEvent = context.SecondsAhead(fact.tick, broadcastTick);

	switch (fact.kind) {
		case FactKind::Kill: {
			if (!context.KnownAt(fact.actor, broadcastTick) ||
			    context.TooLate(fact.tick, broadcastTick, kKillLatestLeadSeconds) ||
			    context.MedicAt(fact.affected, broadcastTick)) {
				return false;
			}

			float duration = DurationWhileAlive(context, fact.actor, broadcastTick, untilEvent + kKillTailSeconds,
			                                    kDeathGraceSeconds);
			FrameKill(context, fact, broadcastTick, duration, candidate);
			return true;
		}
		case FactKind::UberDeploy: {
			int target = context.KnownAt(fact.affected, broadcastTick) ? fact.affected : fact.actor;
			if (!context.KnownAt(target, broadcastTick) || context.Stale(fact.tick, broadcastTick, kUberSeconds)) {
				return false;
			}

			float duration =
			    DurationWhileAlive(context, target, broadcastTick, untilEvent + kUberSeconds, kDeathGraceSeconds);
			candidate.SetPlayer(ShotKind::FirstPerson, target, 0, duration, kPriorityUber, fact.tick, "uber");
			return true;
		}
		case FactKind::MedicDeath: {
			if (!context.KnownAt(fact.affected, broadcastTick) ||
			    context.TooLate(fact.tick, broadcastTick, kMedicDeathLatestLeadSeconds)) {
				return false;
			}

			FrameMedicDeath(context, fact, broadcastTick, untilEvent + kMedicDeathTailSeconds, candidate);
			return true;
		}
		case FactKind::RoundStart:
			if (context.Planned() && HasRollout(context, fact)) {
				return BuildRolloutCandidate(context, fact, broadcastTick, candidate);
			}
			return BuildRoundStartCandidate(context, fact, broadcastTick, useMapCameras, candidate);
		case FactKind::CapStart:
		case FactKind::CapBlocked:
		case FactKind::Captured: {
			if (context.Stale(fact.tick, broadcastTick, kCaptureShotSeconds) ||
			    !IsCaptureWorthShowing(context, fact, input)) {
				return false;
			}

			return BuildCaptureCandidate(context, fact, broadcastTick, untilEvent, useMapCameras, candidate);
		}
		default:
			break;
	}

	return false;
}

bool IsCaptureWorthShowing(const PolicyContext &context, const Fact &fact, const PolicyInput &input) {
	if (fact.kind == FactKind::CapBlocked || input.capturePushPlayers == 0) {
		return true;
	}

	// Objective_GetPoint(fact.point): the live point; only its position is read.
	ControlPointState point;
	if (!context.LivePoint(fact.point, point)) {
		return true;
	}

	if (IsDefendersLastPoint(context, fact)) {
		return true;
	}

	int endTick = fact.tick + context.Ticks(kCaptureShotSeconds);
	int step = context.Ticks(kCaptureCheckStepSeconds);
	for (int tick = fact.tick; tick <= endTick; tick += step) {
		int attackers;
		int defenders;
		CountCapturePlayers(context, point.position, input.captureRadius, fact.team, tick, attackers, defenders);

		if (defenders > 0 || attackers >= input.capturePushPlayers) {
			return true;
		}
	}

	return false;
}

bool BuildCaptureCandidate(const PolicyContext &context, const Fact &fact, int broadcastTick, float untilEvent,
                           bool useMapCameras, Candidate &candidate) {
	std::string reason = FactKindName(fact.kind);
	float duration = untilEvent + kCaptureShotSeconds;

	// The point rig moves with the capture; it takes the shot when it frames
	// the point until a little after the event.
	float onPointRig = PointRigSeconds(context, fact.point, broadcastTick, duration);
	if (onPointRig >= untilEvent + kPointRigTailSeconds) {
		candidate.SetRig(kRigPoint, 0, onPointRig, kPriorityCapture, fact.tick, reason);
		return true;
	}

	// Objective_GetPoint(fact.point): the live point; its position frames the
	// shot, its owner does not matter here.
	ControlPointState point;
	if (context.LivePoint(fact.point, point)) {
		int camera = useMapCameras ? FindCameraForPoint(context.GetCameras(), context.world, point) : kNoCamera;
		if (camera != kNoCamera) {
			candidate.SetCamera(camera, 0, duration, kPriorityCapture, fact.tick, reason);
			return true;
		}

		if (IsRigSteadyFor(context, kRigWide, broadcastTick, duration, duration)) {
			candidate.SetRig(kRigWide, 0, duration, kPriorityCapture, fact.tick, reason);
			return true;
		}

		Vec3 lookAt;
		Vec3 towardSide;
		FrameAroundPoint(context, point, fact.team, broadcastTick, lookAt, towardSide);

		Vec3 origin;
		Vec3 angles;
		if (ComputedCameraFind(context.director, broadcastTick, lookAt, towardSide, context.world, origin, angles)) {
			candidate.SetComputedCamera(origin, angles, 0, duration, kPriorityCapture, fact.tick, reason);
			return true;
		}
	}

	if (!context.KnownAt(fact.actor, broadcastTick)) {
		return false;
	}

	candidate.SetPlayer(ShotKind::Chase, fact.actor, 0, duration, kPriorityCapture, fact.tick, reason);
	return true;
}

bool BuildRoundStartCandidate(const PolicyContext &context, const Fact &fact, int broadcastTick, bool useMapCameras,
                              Candidate &candidate) {
	float untilEvent = context.SecondsAhead(fact.tick, broadcastTick);
	float duration = untilEvent + RoundWaitSeconds(context, fact.tick) + kRoundLiveTailSeconds;
	if (context.Stale(fact.tick, broadcastTick, duration - untilEvent)) {
		return false;
	}

	// The contested point of the sample at the round start; its position
	// from Objective_GetPoint, the live point.
	ObjectiveSample objective;
	ControlPointState point;
	bool hasPoint = context.GetObjective().GetAt(fact.tick, objective) && objective.contestedPoint != kNoPoint &&
	                context.LivePoint(objective.contestedPoint, point);

	if (hasPoint && PointRigSeconds(context, objective.contestedPoint, broadcastTick, duration) >= duration) {
		candidate.SetRig(kRigPoint, 0, duration, kPriorityRoundStart, fact.tick, "round_start");
		return true;
	}

	int camera = hasPoint && useMapCameras ? FindCameraForPoint(context.GetCameras(), context.world, point) : kNoCamera;
	if (camera != kNoCamera) {
		candidate.SetCamera(camera, 0, duration, kPriorityRoundStart, fact.tick, "round_start");
		return true;
	}

	if (IsRigSteadyFor(context, kRigWide, broadcastTick, duration, duration)) {
		candidate.SetRig(kRigWide, 0, duration, kPriorityRoundStart, fact.tick, "round_start");
		return true;
	}

	return false;
}

float RoundWaitSeconds(const PolicyContext &context, int roundStartTick) {
	const Timeline &timeline = context.GetTimeline();
	int horizon = roundStartTick + context.Ticks(kRoundWaitLimitSeconds);
	for (int index = timeline.FirstIndexAtOrAfter(roundStartTick); index < timeline.Length(); index++) {
		const Fact &fact = timeline.Get(index);
		if (fact.tick > horizon) {
			break;
		}
		if (fact.kind == FactKind::RoundActive) {
			return context.SecondsAhead(fact.tick, roundStartTick);
		}
	}

	return kRoundWaitSeconds;
}

int RoundLiveTickAfter(const PolicyContext &context, int roundStartTick) {
	const Timeline &timeline = context.GetTimeline();
	int horizon = std::min(roundStartTick + context.Ticks(kRoundWaitLimitSeconds), context.Plan().lookaheadTick);
	for (int index = timeline.FirstIndexAtOrAfter(roundStartTick); index < timeline.Length(); index++) {
		const Fact &fact = timeline.Get(index);
		if (fact.tick > horizon) {
			break;
		}
		if (fact.kind == FactKind::RoundActive) {
			return fact.tick;
		}
	}
	return 0;
}

bool HasRollout(const PolicyContext &context, const Fact &roundStart) {
	int liveTick = RoundLiveTickAfter(context, roundStart.tick);
	RolloutPlan plan;
	return liveTick != 0 && FindRollout(context.Plan(), liveTick, context.Tuning(), plan);
}

bool BuildRolloutCandidate(const PolicyContext &context, const Fact &roundStart, int broadcastTick,
                           Candidate &candidate) {
	int liveTick = RoundLiveTickAfter(context, roundStart.tick);
	PlanInputs inputs = context.Plan();
	RolloutPlan plan;
	bool isTooEarly = broadcastTick < roundStart.tick + context.Ticks(context.Tuning().rolloutCutDelaySeconds);
	if (isTooEarly || liveTick == 0 || !FindRollout(inputs, liveTick, context.Tuning(), plan)) {
		return false;
	}
	PlannedScene scene = plan.Half(0, inputs, context.Tuning());
	scene.eventTick = roundStart.tick;
	if (broadcastTick >= scene.endTick) {
		return false;
	}
	float duration = context.SecondsAhead(scene.endTick, broadcastTick);
	candidate.SetRig(PlannedRigIndex(PlannedRigType::Rollout), scene.subject, duration, kPriorityRoundStart,
	                 roundStart.tick, "rollout");
	candidate.scene = scene;
	return true;
}

bool BuildRolloutSecondHalf(const PolicyContext &context, int broadcastTick, int shownLiveTick, bool dueNow,
                            Candidate &candidate, int &cutTick) {
	const PlanTuning &tuning = context.Tuning();
	const Timeline &timeline = context.GetTimeline();
	int earliest = broadcastTick - context.Ticks(tuning.rolloutFirstAfterLiveSeconds + tuning.rolloutSecondSeconds);
	int liveTick = 0;
	for (int index = timeline.FirstIndexAtOrAfter(earliest); index < timeline.Length(); index++) {
		const Fact &fact = timeline.Get(index);
		if (fact.tick > broadcastTick) {
			break;
		}
		if (fact.kind == FactKind::RoundActive) {
			liveTick = fact.tick;
		}
	}
	PlanInputs inputs = context.Plan();
	RolloutPlan plan;
	if (liveTick == 0 || liveTick == shownLiveTick || !FindRollout(inputs, liveTick, tuning, plan)) {
		return false;
	}
	PlannedScene scene = plan.Half(1, inputs, tuning);
	if ((dueNow && broadcastTick < plan.cutTick) ||
	    broadcastTick + context.Ticks(tuning.rolloutMinSecondsLeft) > scene.endTick) {
		return false;
	}
	cutTick = plan.cutTick;
	float duration = context.SecondsAhead(scene.endTick, broadcastTick);
	candidate.SetRig(PlannedRigIndex(PlannedRigType::Rollout), scene.subject, duration, kPriorityRoundStart,
	                 plan.cutTick, "rollout");
	candidate.scene = scene;
	return true;
}

bool FrameJump(const PolicyContext &context, int client, int fromTick, int toTick, int broadcastTick,
               JumpPlan &plan, PlannedScene &scene) {
	PlanInputs inputs = context.Plan();
	if (!FindBlastJump(inputs, client, fromTick, toTick, context.Tuning(), plan)) {
		return false;
	}
	scene = plan.Scene(inputs, context.Tuning());
	PlannedRigs &planned = context.director.GetPlannedRigs();
	return planned.SteadyUntil(inputs, scene, broadcastTick, scene.endTick) > broadcastTick &&
	       planned.JumpSeenShare(inputs, scene) >= context.Tuning().jumpMinSeenShare;
}

void FrameKill(const PolicyContext &context, const Fact &fact, int broadcastTick, float duration,
               Candidate &candidate) {
	bool aimKill = fact.detail == kCustomKillHeadshot || fact.detail == kCustomKillBackstab;
	JumpPlan jump;
	PlannedScene scene;
	if (context.Planned() && !aimKill && IsAirborneBlaster(context, fact.actor, fact.tick) &&
	    FrameJump(context, fact.actor, fact.tick - context.Ticks(context.Tuning().jumpHitSeconds), fact.tick,
	              broadcastTick, jump, scene)) {
		scene.endTick = std::max(scene.endTick, broadcastTick + context.Ticks(duration));
		candidate.SetRig(PlannedRigIndex(PlannedRigType::Jump), fact.actor, context.SecondsAhead(scene.endTick,
		                 broadcastTick), kPriorityKill, fact.tick, "air_kill");
		candidate.scene = scene;
		return;
	}
	if (!aimKill && IsAirborneBlaster(context, fact.actor, fact.tick) &&
	    IsRigSteadyFor(context, fact.actor, broadcastTick, duration,
	                   context.SecondsAhead(fact.tick, broadcastTick) + 1.0f)) {
		candidate.SetRig(fact.actor, fact.actor, duration, kPriorityKill, fact.tick, "air_kill");
		return;
	}

	candidate.SetPlayer(ShotKind::FirstPerson, fact.actor, fact.affected, duration, kPriorityKill, fact.tick, "kill");
}

void FrameMedicDeath(const PolicyContext &context, const Fact &fact, int broadcastTick, float duration,
                     Candidate &candidate) {
	float untilDeath = context.SecondsAhead(fact.tick, broadcastTick);
	if (IsRigSteadyFor(context, fact.affected, broadcastTick, duration, untilDeath + 1.0f)) {
		candidate.SetRig(fact.affected, fact.affected, duration, kPriorityMedicDeath, fact.tick, "medic_death");
		return;
	}

	candidate.SetPlayer(ShotKind::FirstPerson, fact.affected, fact.actor, duration, kPriorityMedicDeath, fact.tick,
	                    "medic_death");
}

bool IsAirborneBlaster(const PolicyContext &context, int client, int tick) {
	PlayerSample sample;
	if (client <= 0 || client > kMaxPlayers || !context.GetSnapshots().GetAt(client, tick, sample)) {
		return false;
	}

	bool blaster = sample.playerClass == kClassSoldier || sample.playerClass == kClassDemoman;
	return blaster && sample.alive && !sample.onGround;
}

void FramePlayerFiller(const PolicyContext &context, const PolicyInput &input, int client, float duration,
                       float score, const std::string &reason, int firstPersonStreak, Candidate &candidate) {
	float minShotSeconds = context.SecondsAhead(input.broadcastTick + input.minShotTicks, input.broadcastTick);
	bool idle = score < kFillerActionThreshold;
	JumpPlan jump;
	PlannedScene scene;
	bool blasts = WillJumpSoon(context, client, input.broadcastTick) ||
	              IsAirborneBlaster(context, client, input.broadcastTick);
	int jumpsFrom = input.broadcastTick - context.Ticks(context.Tuning().jumpHitSeconds);
	int jumpsUntil = input.broadcastTick + context.Ticks(kJumpLookaheadSeconds);
	if (context.Planned() && blasts &&
	    FrameJump(context, client, jumpsFrom, jumpsUntil, input.broadcastTick, jump, scene)) {
		candidate.SetRig(PlannedRigIndex(PlannedRigType::Jump), client,
		                 context.SecondsAhead(scene.endTick, input.broadcastTick), score, 0, reason);
		candidate.scene = scene;
		return;
	}
	bool wantsThirdPerson = idle || WillJumpSoon(context, client, input.broadcastTick) ||
	                        IsAirborneBlaster(context, client, input.broadcastTick) ||
	                        firstPersonStreak >= kFirstPersonStreakLimit ||
	                        IsTurningWildly(context, client, input.broadcastTick, duration);

	if (wantsThirdPerson && IsRigSteadyFor(context, client, input.broadcastTick, duration, minShotSeconds)) {
		float steady = RigSteadySeconds(context, client, input.broadcastTick, duration);
		candidate.SetRig(client, client, steady, score, 0, reason);
		return;
	}

	candidate.SetPlayer(ShotKind::FirstPerson, client, 0, duration, score, 0, reason);
}

bool IsTurningWildly(const PolicyContext &context, int client, int broadcastTick, float seconds) {
	const Snapshots &snapshots = context.GetSnapshots();
	int step = context.Ticks(kTurnSampleSeconds);
	int endTick = broadcastTick + context.Ticks(seconds);

	PlayerSample previous;
	if (!snapshots.GetAt(client, broadcastTick, previous)) {
		return false;
	}

	float turned = 0.0f;
	for (int tick = broadcastTick + step; tick <= endTick; tick += step) {
		PlayerSample sample;
		if (!snapshots.GetAt(client, tick, sample) || !sample.alive) {
			break;
		}

		float difference = std::fabs(sample.angles[1] - previous.angles[1]);
		turned += difference > 180.0f ? 360.0f - difference : difference;
		previous = sample;
	}

	return turned / seconds > kWildTurnDegreesPerSecond;
}

bool WillJumpSoon(const PolicyContext &context, int client, int broadcastTick) {
	const Timeline &timeline = context.GetTimeline();
	int horizon = broadcastTick + context.Ticks(kJumpLookaheadSeconds);
	for (int index = timeline.FirstIndexAtOrAfter(broadcastTick); index < timeline.Length(); index++) {
		const Fact &fact = timeline.Get(index);
		if (fact.tick > horizon) {
			break;
		}
		if (fact.kind == FactKind::Jump && fact.actor == client) {
			return true;
		}
	}

	return false;
}

bool IsRigSteadyFor(const PolicyContext &context, int rig, int broadcastTick, float wantedSeconds,
                    float minimumSeconds) {
	return RigSteadySeconds(context, rig, broadcastTick, wantedSeconds) >= minimumSeconds;
}

float RigSteadySeconds(const PolicyContext &context, int rig, int broadcastTick, float wantedSeconds) {
	int until = context.RigSteadyUntil(rig, broadcastTick, broadcastTick + context.Ticks(wantedSeconds));
	return context.SecondsAhead(until, broadcastTick);
}

float PointRigSeconds(const PolicyContext &context, int point, int broadcastTick, float wantedSeconds) {
	RigSample sample;
	if (point == kNoPoint || !context.GetRigs().GetAt(kRigPoint, broadcastTick, sample) || sample.point != point) {
		return 0.0f;
	}

	return RigSteadySeconds(context, kRigPoint, broadcastTick, wantedSeconds);
}

bool IsWideShot(const Candidate &candidate) {
	return candidate.kind == ShotKind::Fixed || (candidate.kind == ShotKind::Rig && IsWorldRig(candidate.rig));
}

bool IsWorldRig(int rig) {
	if (IsPlannedRig(rig)) {
		PlannedRigType type = PlannedRigTypeOf(rig);
		return type != PlannedRigType::Follow && type != PlannedRigType::Jump;
	}
	return rig == kRigWide || rig == kRigPoint;
}

float DurationWhileAlive(const PolicyContext &context, int client, int broadcastTick, float wantedSeconds,
                         float graceSeconds) {
	int deathTick =
	    context.GetSnapshots().FirstDeathBetween(client, broadcastTick, broadcastTick + context.Ticks(wantedSeconds));
	if (deathTick == 0) {
		return wantedSeconds;
	}

	float untilDeath = context.SecondsAhead(deathTick, broadcastTick) + graceSeconds;
	return untilDeath < wantedSeconds ? untilDeath : wantedSeconds;
}

}  // namespace director
