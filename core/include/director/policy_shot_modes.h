// Copyright 2026 ETF2L Contributors, Dave
//
// Shot modes (shot_modes.inc): which kind of shot frames which situation, as
// candidates for the cut policy. First person shows aim and is what viewers
// of competitive TF2 expect for frags. A blast jumper's or an airborne
// explosives class's kill reads better from behind, as does a medic's death.
// Backstabs and headshots stay in first person.
#pragma once

#include <string>

#include "director/candidates.h"
#include "director/planned_rigs.h"
#include "director/timeline.h"

namespace director {

struct PolicyContext;

constexpr int kCustomKillHeadshot = 1;  // CUSTOM_KILL_HEADSHOT
constexpr int kCustomKillBackstab = 2;  // CUSTOM_KILL_BACKSTAB

// A filler player turning faster than this on average is shown from behind.
constexpr float kWildTurnDegreesPerSecond = 120.0f;  // WILD_TURN_DEGREES_PER_SECOND
constexpr float kTurnSampleSeconds = 0.5f;           // TURN_SAMPLE_SECONDS

// Facts that make a forced shot.
bool IsForcedKind(FactKind kind);

// The forced candidate of a fact, framed from broadcastTick on. Returns false
// when the fact makes no shot then.
bool BuildForcedCandidate(const PolicyContext &context, const Fact &fact, int broadcastTick, const PolicyInput &input,
                          Candidate &candidate);
// A capture makes a forced shot when it is part of the fight: a block, a
// capture of the defenders' last point, a defender near the point or most of
// the attacking team on it, at any snapshot from the event until the shot
// would end.
bool IsCaptureWorthShowing(const PolicyContext &context, const Fact &fact, const PolicyInput &input);
bool BuildCaptureCandidate(const PolicyContext &context, const Fact &fact, int broadcastTick, float untilEvent,
                           bool useMapCameras, Candidate &candidate);
// An establishing shot of the contested point from the round start until
// shortly after the round goes live.
bool BuildRoundStartCandidate(const PolicyContext &context, const Fact &fact, int broadcastTick, bool useMapCameras,
                              Candidate &candidate);
// Seconds from the round start until the round goes live, from the timeline,
// or kRoundWaitSeconds when that is not known yet.
float RoundWaitSeconds(const PolicyContext &context, int roundStartTick);

// With planned rigs, the round start shot is the rollout's first half, from
// shortly after the round start fact until the rollout's cut, when the round
// going live and its contested point are known (HasRollout); else the causal
// round start shot is taken. Returns false before its cut.
bool HasRollout(const PolicyContext &context, const Fact &roundStart);
bool BuildRolloutCandidate(const PolicyContext &context, const Fact &roundStart, int broadcastTick,
                           Candidate &candidate);
// The rollout's second half of the round that went live last (within the
// rollout's length before broadcastTick), unless that round is shownLiveTick:
// due from its cut (cutTick receives it) until its fixed length is over.
// With dueNow false it is built before its cut too, framed from
// broadcastTick on, for the policy to see it coming.
bool BuildRolloutSecondHalf(const PolicyContext &context, int broadcastTick, int shownLiveTick, bool dueNow,
                            Candidate &candidate, int &cutTick);
// The tick the round that started at roundStartTick went live, 0 when the
// timeline does not tell within kRoundWaitLimitSeconds and the lookahead.
int RoundLiveTickAfter(const PolicyContext &context, int roundStartTick);

// With planned rigs: the first blast jump of client taking off from fromTick
// to toTick that makes a jump shot from broadcastTick on; plan and scene
// receive it.
bool FrameJump(const PolicyContext &context, int client, int fromTick, int toTick, int broadcastTick,
               JumpPlan &plan, PlannedScene &scene);
void FrameKill(const PolicyContext &context, const Fact &fact, int broadcastTick, float duration,
               Candidate &candidate);
void FrameMedicDeath(const PolicyContext &context, const Fact &fact, int broadcastTick, float duration,
                     Candidate &candidate);
// A soldier or demoman in the air at tick.
bool IsAirborneBlaster(const PolicyContext &context, int client, int tick);
// A player shot for a filler: from behind on a rig when nothing happens, when
// the player is about to jump, turns wildly or the last shots were all first
// person; else first person.
void FramePlayerFiller(const PolicyContext &context, const PolicyInput &input, int client, float duration,
                       float score, const std::string &reason, int firstPersonStreak, Candidate &candidate);
// True if the player turns their view faster than viewers can follow, on
// average over the next seconds.
bool IsTurningWildly(const PolicyContext &context, int client, int broadcastTick, float seconds);
bool WillJumpSoon(const PolicyContext &context, int client, int broadcastTick);

// True if the rig is steady for at least minimumSeconds from broadcastTick
// on, looking no further than wantedSeconds.
bool IsRigSteadyFor(const PolicyContext &context, int rig, int broadcastTick, float wantedSeconds,
                    float minimumSeconds);
float RigSteadySeconds(const PolicyContext &context, int rig, int broadcastTick, float wantedSeconds);
// The seconds from broadcastTick on, up to wantedSeconds, for which the point
// rig frames point and stays steady; 0 when it does not frame it then.
float PointRigSeconds(const PolicyContext &context, int point, int broadcastTick, float wantedSeconds);

bool IsWideShot(const Candidate &candidate);
// The rigs that frame a place rather than follow a player.
bool IsWorldRig(int rig);

// The shot length for a player from broadcastTick: wantedSeconds, or up to
// graceSeconds after the player's death if that comes first.
float DurationWhileAlive(const PolicyContext &context, int client, int broadcastTick, float wantedSeconds,
                         float graceSeconds);

}  // namespace director
