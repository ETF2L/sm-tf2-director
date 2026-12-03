// Copyright 2026 ETF2L Contributors, Dave
//
// Every constant of the planned camera rigs in one place, with the plan's
// start values: tuning a planned rig is one edit here and a suite run.
//
// The planned rigs are computed at the broadcast tick from what the stores
// know up to the live tick (the broadcast tick plus tv_delay) and replace
// the causal rig programs' poses for the shot on air (planned_rigs.h).
#pragma once

namespace director {

// How fast a planned rig may move and turn.
struct PlanLimits {
	float speed = 600.0f;         // camera, units per second
	float turn = 120.0f;          // view direction, degrees per second
	float acceleration = 1500.0f; // camera, units per second squared
	float turnAcceleration = 480.0f;  // view direction, degrees per second squared
	// The speed and acceleration limit the camera's motion relative to its
	// target's anchor (the subject's eyes) instead of in the world: a rig
	// that rides with its player, whom no world speed limit could follow.
	bool relativeToAnchor = false;
};

struct PlanTuning {
	// ------------------------------------------------------------ planner
	// Poses are planned this many server ticks apart (the replay's rig step
	// and the fine samples' interval).
	int poseTicks = 4;
	// The planner plans at most this far ahead of the broadcast tick.
	float horizonSeconds = 10.0f;
	// What the planner may read ahead of the broadcast tick when the
	// timeline records no tv_delay (the recorded golden matches): the
	// plugin's real delay is never under this.
	float offlineLookaheadSeconds = 10.0f;
	// The plan runs this far past the shot's planned end, so a held shot
	// keeps moving.
	float tailSeconds = 1.5f;
	// Within a shot the camera flies; it cuts only when the flight would take
	// longer (sm_etf2l_director_rig_max_flight).
	float maxFlightSeconds = 4.0f;
	// The planner keeps below the limits by this share, so the rounding of
	// the logged poses never shows a violation.
	float limitMargin = 0.96f;
	// How fast the camera closes in on where it should be, per second, on
	// top of following the target's own motion.
	float positionGain = 3.0f;
	float turnGain = 4.0f;
	// The hull the planner keeps the camera's box clear with (half size): the
	// free space, its routes and every path of the world rigs (wide, point,
	// rollout, jump, push) keep this far from walls.
	float hull = 32.0f;
	// A rig that rides with its anchor (the follow rig over its player's
	// shoulder) keeps the causal rigs' clearance (kRigHull) instead: its
	// player comes within 24 units of walls, and a wider box would pull the
	// camera into the player's head there.
	float anchorRideHull = 10.0f;
	// A wide, point or push camera whose spot the walls would pull in under
	// this share of its distance from its look point holds its place.
	float worldMinReach = 0.5f;
	// A route point counts as reached this close.
	float routeReachDistance = 48.0f;

	// Per rig type (planned_rigs.h).
	// The follow rig rides with its player over the shoulder and keeps its
	// look: its limits hold relative to the player.
	PlanLimits followLimits{600.0f, 120.0f, 1500.0f, 480.0f, true};
	// The wide rig moves and turns 15% slower than the others, so its long
	// shots of the fight are calmer.
	PlanLimits wideLimits{510.0f, 102.0f, 1275.0f, 408.0f, false};
	PlanLimits pointLimits;
	PlanLimits rolloutLimits;
	PlanLimits jumpLimits;
	PlanLimits pushLimits;

	// --------------------------------------------------------- free space
	// The coarse grid: cubes of this size, tested with hull traces where no
	// player has been.
	float gridCell = 64.0f;
	// Long ways around are searched on a second grid of cells this many
	// times as large.
	int gridCoarseFactor = 3;
	// A route search gives up after this many cells.
	int routeMaxCells = 2500;
	// The route searches of one director step's plan expand at most this
	// many cells altogether; then the plan searches no more routes (as if
	// there were none). A camera pressed against a wall searches at every
	// pose; the recorded matches need at most 20166 cells in a step
	// (cp_snakewater's fine timeline; 12979 on the golden ones).
	int stepRouteCells = 40000;

	// ------------------------------------------------------------- follow
	float followBack = 125.0f;
	float followAirBack = 175.0f;
	float followRight = 32.0f;
	float followUp = 14.0f;
	float followLookAhead = 600.0f;
	float followPitchShare = 0.6f;
	float followOrbitPitchShare = 0.7f;
	float followOrbitPitchMin = -10.0f;
	float followOrbitPitchMax = 35.0f;
	// The aim the camera turns after: the mean over this much of the future.
	float followAimLeadSeconds = 0.6f;
	// The back distance follows the air state smoothed over this window.
	float followBackSmoothSeconds = 0.8f;
	// Walls this far ahead pull the camera in before they come.
	float followWallLeadSeconds = 0.6f;
	float followDeathBack = 210.0f;
	float followDeathUp = 70.0f;
	float followDeathPitch = 20.0f;
	float followDeathPullSeconds = 2.5f;
	float followUsableAfterDeathSeconds = 3.0f;
	// The camera's target is smoothed over this window (seconds, centered).
	float followSmoothSeconds = 0.3f;

	// ------------------------------------------------------- wide and point
	// The look point and the camera's target are smoothed over this window.
	float wideSmoothSeconds = 1.0f;
	float pointSmoothSeconds = 1.2f;
	// A spot is judged over this much of the shot ahead, at this step.
	float spotJudgeSeconds = 6.0f;
	float spotJudgeStepSeconds = 1.0f;
	// The held spot is given up when it loses its view this soon.
	float spotFailAheadSeconds = 2.5f;
	// Scores of a spot: per subject seen, for room around the camera, per
	// degree off the wanted side.
	float spotScorePerSubject = 10.0f;
	float spotScoreRoom = 20.0f;
	float spotScorePerDegree = 0.05f;
	float spotRoomDistance = 160.0f;
	// A wide, point, jump or push spot is taken only when its view is open
	// (SpotViewCoverage at most spotMaxCovered), unless no spot's is: the
	// mean of the view's share covered in front of the look point (nearer
	// than spotForegroundShare of the way to it) and of its share covered up
	// to spotBackgroundDistance behind it (a wall right behind the players).
	float spotForegroundShare = 0.6f;
	float spotBackgroundDistance = 300.0f;
	float spotMaxCovered = 0.3f;
	// A new spot for a camera on air loses this much per 100 units of flight
	// to it; one further than this share of a max_flight is never taken.
	float spotScorePerFlight100 = 1.5f;
	float spotMaxFlightShare = 0.8f;
	int spotMaxScored = 24;
	// The wide rig's camera stands at least this far from its look point;
	// where no spot that far has a view, there is no wide shot.
	float wideMinDistance = 700.0f;
	// The point rig stands low behind the capturing team's group, pointBack
	// behind it and pointUp above its eyes, and looks ahead towards the next
	// point in the team's direction (or where the enemies come from), at a
	// look point at most pointLookDistance away, short of the walls.
	float pointBack = 300.0f;
	float pointUp = 40.0f;
	float pointLookDistance = 800.0f;
	// The capturing team's group: its alive players this near the point.
	float pointGroupRadius = 1600.0f;
	// A planned wide or point shot goes on air only when this share of its
	// targets over the coming seconds sees its look point (as a pose's
	// usable); the one on air ends when none of its planned poses over the
	// next worldBlindSeconds sees what it looks at.
	float worldMinSightShare = 0.8f;
	float worldBlindSeconds = 1.5f;

	// ------------------------------------------------------------ rollout
	// The rollout's first half cuts this long after the round start, once
	// the players stand in their spawn.
	float rolloutCutDelaySeconds = 0.6f;
	float rolloutAhead = 350.0f;
	float rolloutUp = 85.0f;
	float rolloutSmoothSeconds = 0.8f;
	// The biggest group of a team without a medic: its players this close
	// to one another.
	float rolloutGroupRadius = 700.0f;
	// Fixed lengths, so both teams' rollouts are seen on every map: the first
	// half (from its cut on, through the players frozen in their spawn) ends
	// this long after the round goes live, the second half lasts this long,
	// then the normal policy takes over.
	float rolloutFirstAfterLiveSeconds = 5.5f;
	float rolloutSecondSeconds = 5.5f;
	// The second half is not cut to with less than this left of it.
	float rolloutMinSecondsLeft = 2.5f;

	// --------------------------------------------------------------- jump
	// A blast jump makes a jump shot with damage or a kill this soon after
	// its takeoff.
	float jumpHitSeconds = 3.0f;
	float jumpBeforeSeconds = 0.5f;
	// A filler may take the jump shot this early before the takeoff (when
	// the policy sees the jump coming, kJumpLookaheadSeconds).
	float jumpEarliestSeconds = 2.5f;
	float jumpAfterSeconds = 1.5f;
	// The camera stands far enough to fit the flight in this share of its
	// view, never nearer than jumpMinDistance and never farther from the
	// arc's middle than jumpMaxDistance (a long flight then does not fit; the
	// camera turns along with the jumper).
	float jumpFitShare = 0.6f;
	float jumpMinDistance = 450.0f;
	float jumpMaxDistance = 1000.0f;
	// No point of the flight comes nearer the camera than this.
	float jumpNearestDistance = 300.0f;
	float jumpHeightShare = 0.3f;
	// The camera drifts this share of the jumper's motion around the arc's
	// middle, so the side view is not frozen.
	float jumpDriftShare = 0.15f;
	float jumpSmoothSeconds = 0.4f;
	// A jump shot needs its camera to see this share of the arc.
	float jumpMinSeenShare = 0.75f;
	// A landing: on the ground this long after the takeoff at the earliest.
	float jumpMinAirSeconds = 0.25f;

	// --------------------------------------------------------------- push
	// A push is the medic going through a choke towards the enemies, an
	// enemy within pushEnemyNear of him, with at least pushTeammatesThrough
	// teammates going through it within pushTeammateSeconds of him. The
	// chokes are the narrowings of the routes between neighbouring control
	// points (widths traced pushChokeRange to each side) under
	// pushChokeMaxWidth, the narrowest within pushChokeSpacing; going
	// through one is crossing its middle's plane within pushChokeReach of it.
	// The routes the chokes lie on are searched with a box of
	// pushChokeHull (half size) on the grid, through the world alone: a
	// player's width, so they go through the doors players use.
	float pushChokeHull = 24.0f;
	float pushChokeRange = 1024.0f;
	float pushChokeMaxWidth = 600.0f;
	float pushChokeSpacing = 300.0f;
	float pushChokeReach = 300.0f;
	float pushEnemyNear = 1500.0f;
	// Going through, not standing in it: pushThroughDistance before the
	// choke's plane within pushApproachSeconds before the crossing, and that
	// far past it within pushTeammateSeconds after.
	float pushThroughDistance = 150.0f;
	float pushApproachSeconds = 4.0f;
	// After the passage the medic and the teammates going through with him
	// keep going: pushKeepGoingSeconds later each is pushThroughDistance
	// nearer the middle of the enemies within pushRadius of the choke (a
	// respawn far away does not move it); and a fight follows: a kill or damage
	// between the two teams within pushFightSeconds.
	float pushKeepGoingSeconds = 2.0f;
	float pushFightSeconds = 6.0f;
	int pushTeammatesThrough = 1;
	float pushTeammateSeconds = 2.0f;
	float pushRadius = 1600.0f;
	// The shot starts pushBeforeSeconds before the medic's passage, low
	// behind him along his movement (pushBack back, pushUp above his eyes),
	// looking pushLookAhead ahead of him; it moves forward through the
	// pushing players at that height, turning towards both teams, and from
	// pushFlyoverSeconds into the shot takes the overview of both teams, at
	// most pushOverviewPitch degrees above their middle and
	// pushOverviewDistance away.
	float pushBeforeSeconds = 1.0f;
	float pushBack = 200.0f;
	float pushUp = 50.0f;
	float pushLookAhead = 400.0f;
	float pushFlyoverSeconds = 1.5f;
	float pushOverviewPitch = 35.0f;
	float pushOverviewDistance = 1000.0f;
	// The pushing team turns back when its centroid gets this much further
	// from the point than its nearest.
	float pushTurnBackDistance = 700.0f;
	// A wipe: the pushing team down to this many alive players.
	int pushWipePlayers = 1;
	float pushSmoothSeconds = 1.0f;
	// A push ends after this long at the latest (the longest shot).
	float pushMaxSeconds = 10.0f;
	// Over the rest of the push the camera drifts with the fight's middle
	// by this share.
	float pushDriftShare = 0.2f;
	// The flight from behind the medic to the push's spot is at most this
	// long, so the camera is there while the push lasts.
	float pushMaxFlight = 900.0f;
	// A push shot is offered this long after the push starts at the latest.
	float pushOfferSeconds = 4.0f;

	// --------------------------------------------------------------- cost
	// The traces a director step's planned rigs may send to the world (the
	// game server's IEngineTrace, on its main thread), not counting those
	// the trace memo answers. Once they are spent, the step judges no new
	// jump or world spot (they are judged by a later step), a spot choice
	// takes the best of the spots judged so far, route searches stop before
	// their next cell, the map's chokes are searched on by a later step
	// (from the next width sample, or their route searched again, which
	// costs only the traces not made yet), and the plan keeps the previous
	// one or ends at the near horizon (budgetNearSeconds): a step traces at
	// most the budget and one spot's, pose's or route cell's work after it.
	// The recorded matches need at most 36601 traces in a step (a route
	// search on cp_snakewater's fine timeline; 26145 on the golden ones,
	// measured on 2026-11-30, p99 about 2000), so no step of the suite
	// reaches it and the replays stay as without a budget.
	int stepTraceBudget = 60000;
	// With the budget spent, the poses up to this far ahead of the broadcast
	// tick are still planned: the next director step (0.25 s on) sends them
	// before it plans again, with a margin of one step.
	float budgetNearSeconds = 0.5f;
	// The trace memo (trace_memo.h) keeps at most this many answers, then
	// forgets them all (two table slots of 92 bytes per answer: 12 MB). The
	// planned rigs pass on about 6600 traces in the 40 director steps (10 s)
	// over which a held spot or a path is traced again, at most 36601 in one
	// step, on the recorded matches.
	int traceMemoCapacity = 65536;

	// ------------------------------------------------------------- policy
	// A planned candidate is eligible when its quality (0 to 1: subjects
	// seen, room, flight) reaches this.
	float minimumQuality = 0.35f;
	// A kill is shown by a planned world shot when both players are within
	// this angle of its view and this distance of it, in sight.
	float coverAngle = 35.0f;
	float coverDistance = 2200.0f;

	// The clearance of a rig with these limits.
	float HullOf(const PlanLimits &limits) const { return limits.relativeToAnchor ? anchorRideHull : hull; }
};

}  // namespace director
