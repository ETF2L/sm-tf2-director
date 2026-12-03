// Copyright 2026 ETF2L Contributors, Dave
//
// Scoring (scoring.inc): how much a player is about to matter to the viewers,
// from what they will do and what will happen to them in the window after
// the broadcast tick, weighted towards the near future, plus a little for the
// situation they are in at the broadcast tick. The timeline holds the
// server's past, so this is a lookup of the viewers' future.
#pragma once

#include "director/snapshots.h"
#include "director/timeline.h"

namespace director {

// Points per fact in the window, before the time weight.
constexpr float kScoreDamagePerPoint = 0.5f;  // SCORE_DAMAGE_PER_POINT
constexpr float kScoreKill = 60.0f;           // SCORE_KILL
constexpr float kScoreAssist = 20.0f;         // SCORE_ASSIST
constexpr float kScoreDeath = 15.0f;          // SCORE_DEATH
constexpr float kScoreUberReceived = 80.0f;   // SCORE_UBER_RECEIVED
constexpr float kScoreUberGiven = 40.0f;      // SCORE_UBER_GIVEN
constexpr float kScoreMedicDying = 50.0f;     // SCORE_MEDIC_DYING
constexpr float kScoreCapBlock = 40.0f;       // SCORE_CAP_BLOCK
constexpr float kScoreJump = 10.0f;           // SCORE_JUMP

// Situation at the broadcast tick.
constexpr float kScoreUberReady = 30.0f;       // SCORE_UBER_READY
constexpr float kScoreBeingHealed = 5.0f;      // SCORE_BEING_HEALED
constexpr float kScoreSpyDowntime = 8.0f;      // SCORE_SPY_DOWNTIME
constexpr float kScoreSniperDowntime = 5.0f;   // SCORE_SNIPER_DOWNTIME
constexpr float kUberReadyCharge = 0.9f;       // UBER_READY_CHARGE

// A fact at the far end of the window counts this fraction of one at the start.
constexpr float kScoreFarWeight = 0.5f;  // SCORE_FAR_WEIGHT

// Scoring_PlayerFutureScore.
float PlayerFutureScore(const Timeline &timeline, const Snapshots &snapshots, int client, int broadcastTick,
                        int windowTicks);
// FactScoreForPlayer: the points of one fact for client, before the time weight.
float FactScoreForPlayer(const Fact &fact, int client);
// SituationScore: the points of client's state at broadcastTick.
float SituationScore(const Snapshots &snapshots, int client, int broadcastTick);
// TimeWeight: 1.0 at the broadcast tick, falling linearly to kScoreFarWeight
// at the window's end.
float TimeWeight(int ticksAhead, int windowTicks);

}  // namespace director
