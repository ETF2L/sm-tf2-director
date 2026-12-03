// Copyright 2026 ETF2L Contributors, Dave
//
// Wide shots for the cut policy (overviews.inc): of a team fight, of the
// contested point, establishing shots, and whether the wide shot on air
// already shows an event.
#pragma once

#include "director/candidates.h"
#include "director/objective.h"
#include "director/rigs.h"

namespace director {

struct PolicyContext;

// A wide shot of a team fight: the wide rig when it sees the fight for
// duration, else, when both teams gather at the contested point, the point
// rig, a map camera or a computed camera. Not within kWideRepeatSeconds of
// the last wide shot (lastWideTick, 0 for none).
bool FindFightOverview(const PolicyContext &context, const PolicyInput &input, float duration, int lastWideTick,
                       Candidate &candidate);
// With planned rigs: a push shot of a team's push that started at most
// pushOfferSeconds before the broadcast tick and lasts at least duration
// (the newer push of the two teams), at score.
bool FindPushShot(const PolicyContext &context, const PolicyInput &input, float duration, float score,
                  Candidate &candidate);
// With planned rigs: the push shot of a team's push that started with an
// uber. While the uber's first person shot is on air it is due at the push's
// start (the push takes the uber's shot over), at the latest when that shot
// is over (currentOver: its time is up or its subject gone); otherwise
// kUberSeconds after the uber. dueTick receives it. The
// push must still go on for a minimum shot then and not be shownPushKey's
// (the push shown last). With dueNow false it is built before it is due too,
// framed from the broadcast tick on, for the policy to see it coming. The
// shot has kill priority, so a kill due at the same time comes first.
bool BuildPushAfterUber(const PolicyContext &context, const PolicyInput &input, bool currentOver, int64_t shownPushKey,
                        bool dueNow, Candidate &candidate, int &dueTick);

// With planned rigs, a push of either team (FindPush) as a forced shot of
// kPriorityPush: due once the broadcast reaches its start (pushBeforeSeconds
// before the medic's passage) and for kPushLateSeconds after it, unless it is
// shownPushKey's or ends within a minimum shot. With dueNow false it is
// built before it is due too, up to horizon, framed from the broadcast tick
// on, for the policy to see it coming; dueTick receives its start.
bool BuildForcedPush(const PolicyContext &context, const PolicyInput &input, int64_t shownPushKey, bool dueNow,
                     int horizon, Candidate &candidate, int &dueTick);
// Alive players with an enemy within kEngagedRadius.
int CountEngagedPlayers(const PolicyContext &context, int tick);
// A wide shot of the contested point when nothing happens and viewers have
// not seen the whole picture for a while.
bool FindEstablishingShot(const PolicyContext &context, const PolicyInput &input, int lastWideTick,
                          Candidate &candidate);
// True if the wide or point rig is on air and already shows the players of
// the event.
bool CurrentWideShotCovers(const PolicyContext &context, const PolicyInput &input, const Candidate &forced);
bool IsInWideView(const PolicyContext &context, const RigSample &rig, int client, int tick);
// With planned rigs: true if the planned world shot on air shows the
// players of the event at its tick in its planned pose, in sight.
bool PlannedShotCovers(const PolicyContext &context, const PolicyInput &input, const Candidate &forced);
// The team that does not own the point, red when it is neutral.
int AttackingTeam(const ControlPointState &point);
// Where a computed camera should look and from which side: at the players
// around the point, from behind the attacking team; the map's forward axis
// when nobody is around.
void FrameAroundPoint(const PolicyContext &context, const ControlPointState &point, int attackingTeam,
                      int broadcastTick, Vec3 &lookAt, Vec3 &towardSide);
// Centroid of a team's alive players within kFightRadius of position.
// Returns the count.
int TeamCentroidNear(const PolicyContext &context, Vec3 position, int team, int broadcastTick, Vec3 &centroid);
bool IsFightGathering(const PolicyContext &context, Vec3 position, int broadcastTick);

}  // namespace director
