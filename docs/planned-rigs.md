# The planned rigs

The planned rigs are the director's moving cameras, planned from the known future. This page
explains how they are planned, how each of the six types behaves, what they cost, and where their
tuning values live. Read [how the director works](how-it-works.md#camera-rigs) first for what a rig
is.

## Contents

- [Why plan the cameras](#why-plan-the-cameras)
- [How a planned shot is planned](#how-a-planned-shot-is-planned)
- [Limits](#limits)
- [The six rig types](#the-six-rig-types)
- [Planned shots in the cut policy](#planned-shots-in-the-cut-policy)
- [What a director step costs](#what-a-director-step-costs)
- [Known weaknesses](#known-weaknesses)
- [Tuning](#tuning)

## Why plan the cameras

The causal rigs react to what is happening now. When a player turns a corner, a causal camera
notices only afterwards and has to catch up: it moves fast, turns hard, or loses sight of the
player behind the corner.

The director knows up to `tv_delay` seconds of the future. A planned rig uses it: it knows where its
subject will be, so it can start moving early, fly a smooth path around walls and stay within its
speed and turn limits. On the eight recorded matches, the planned rigs spend 1.6 seconds per match
on average inside solid or with a blocked path, where the causal ones spend 21, and the rigs that do
not ride with a player never exceed their limits. See [results](results.md#causal-and-planned-rigs).

## How a planned shot is planned

At every director step, the shot on air is planned anew:

- **From what is known.** The planner reads the stores up to the live tick, the broadcast tick
  plus `tv_delay`. A timeline log without a delay, such as one written by `tf2-director timeline`,
  is planned with 10 seconds of lookahead (`offlineLookaheadSeconds`).
- **As far as useful.** The plan reaches at most 10 seconds ahead of the broadcast tick
  (`horizonSeconds`), and 1.5 seconds past the shot's planned end (`tailSeconds`), so a shot that is
  held keeps moving.
- **In poses.** A plan is a list of poses (camera position and look point) 4 ticks apart
  (`poseTicks`). Between two poses a frame shows the camera on the line from one to the next.
- **Around walls.** The camera keeps 32 units from walls (`hull`). Where its target lies behind a
  wall, it searches a route through free space: a grid of 64 unit cells (`gridCell`), plus the
  positions players have stood at, searched with A*.
- **Flying or cutting.** Within a shot, the camera flies to a new spot. A flight longer than 4
  seconds (`maxFlightSeconds`, the `rigMaxFlight` setting) cuts instead.

Each planned rig has two entity pairs. A new scene takes the pair the previous scene of the same
type did not use, so a cut never moves the camera spectators are watching.

## Limits

Every planned rig moves within limits on speed, turn rate and their accelerations. The planner
keeps 4 percent below them (`limitMargin` 0.96), so the rounding of the logged poses never shows a
violation.

| Rig | Speed | Turn | Acceleration | Turn acceleration | Measured against |
|---|---|---|---|---|---|
| Follow | 600 u/s | 120 deg/s | 1500 u/s2 | 480 deg/s2 | its player |
| Wide | 510 u/s | 102 deg/s | 1275 u/s2 | 408 deg/s2 | the world |
| Point, rollout, jump, push | 600 u/s | 120 deg/s | 1500 u/s2 | 480 deg/s2 | the world |

The follow rig's limits hold relative to its player, so it rides along at any speed. A speed limit
relative to the world would make it trail a fast player by 600 to 2000 units. The wide rig is 15
percent slower than the others, which makes its long shots of a fight calmer.

## The six rig types

### Follow (rig 103)

Rides over a player's right shoulder: 125 units back (175 in the air), 32 to the right and 14 up,
looking where the player will aim over the next 0.6 seconds. Walls ahead pull the camera in before
they arrive.

It keeps 10 units from walls instead of 32 (`anchorRideHull`): a player comes within
24 units of walls, and a wider box would pull the camera into the player's head. When its player
dies it pulls back from the body over 2.5 seconds.

### Wide (rig 104)

Frames the team fight from a distance. Its spot is chosen from many candidates around the fight:
each is scored by how many of the fight's players it sees, how much room it has and how far it is
from the wanted side, over the next 6 seconds of the shot (`spotJudgeSeconds`). The camera stands
at least 700 units from its look point (`wideMinDistance`); where no spot that far has a view, there
is no wide shot.

### Point (rig 105)

Frames a control point from low behind the capturing team's group: 300 units back and 40 above
their eyes (`pointBack`, `pointUp`). It looks along the route from the point towards the next point
in that team's direction, at the farthest route point it sees within 800 units
(`pointLookDistance`). On king of the hill maps and a team's last point it looks towards where the
enemies come from. The capturing team is the point's capping team, else the enemy of its owner,
else the team with more players near.

### Rollout (rig 106)

Shows each team's way out of spawn at the start of a round, from ahead of the team, in two parts:

- **Framing:** 350 units ahead of the team and 85 up, about 14 degrees down (`rolloutAhead`,
  `rolloutUp`).
- **Order:** the attackers first; on a neutral point, the team farther from the point.
- **First part:** starts 0.6 seconds after the round start and ends 5.5 seconds after the round
  goes live (`rolloutFirstAfterLiveSeconds`).
- **Second part:** the other team, for 5.5 seconds (`rolloutSecondSeconds`). Then the normal cut
  takes over.

A rollout shot runs to the end of its length, so its cuts land where stated, to within the
director's quarter second step.

### Jump (rig 107)

Shows a rocket or sticky jump from the side. A jump gets a shot when damage or a kill follows
within 3 seconds of the takeoff (`jumpHitSeconds`).

- **Spot:** chosen once per jump from up to 120 candidates on both sides of the flight.
- **Distance:** around one that fits the flight into 60 percent of the view, between 450 and 1000
  units (`jumpMinDistance`, `jumpMaxDistance`). No candidate is farther than 1000 units from the
  middle of the arc, or nearer than 300 units to any point of the flight.
- **Sight:** the camera must see 75 percent of the arc.
- **Drift:** the camera drifts a little with the jumper, so the side view is not frozen.

### Push (rig 108)

Shows a team pushing through a choke onto the enemy, led by its medic. A push is:

- the medic going through a choke towards the enemies, with at least one teammate going through
  within 2 seconds;
- an enemy within 1500 units of the medic at the passage;
- the medic and those teammates still moving towards the enemies 2 seconds later;
- and a fight, a kill or damage between the teams, within 6 seconds.

The chokes are found once per map, from the world alone: the control points' areas and the
narrowings under 600 units wide along the routes between neighbouring points. The routes are
searched with a box the width of a player (48 units), so they go through the doors players use.
Because chokes do not depend on the players, a live server, a replay and the tool find the same
ones. On the recorded matches this finds 2.5 pushes per round on average.

The shot starts 1 second before the medic's passage, low behind the medic, moves forward through the
pushing players, and from 1.5 seconds on takes an overview of both teams. It ends after at most 10
seconds, when the pushing team turns back or is wiped out.

## Planned shots in the cut policy

The planned rigs also change which shots are chosen:

- **Quality gate.** A planned candidate is offered only when its quality (subjects seen, room,
  length of the flight) reaches 0.35 out of 1 (`minimumQuality`).
- **Wide and point shots** go on air only when 80 percent of their poses over the coming seconds
  see their look point (`worldMinSightShare`). One on air ends when none of its poses over the next
  1.5 seconds sees what it looks at (`worldBlindSeconds`).
- **Spot framing.** Wide, point, jump and push spots are taken with an open view first: at most 30
  percent of the view may be covered by walls, beams or props in front of the look point or up to
  300 units behind it (`spotMaxCovered`). Floors do not count.
- **Pushes are forced shots** of priority 110: above kills and captures, below medic deaths and
  ubers. As a forced shot, a push is offered until 3 seconds after its start; as an ordinary
  candidate, until 4 seconds after (`pushOfferSeconds`). A kill, medic death or uber that the push
  camera shows keeps the push on air; a capture never cuts it.
- **Push after an uber.** A push that starts with an uber gets its shot once the uber's first
  person shot is over, 8 seconds after the uber or earlier when that shot ends. If the push's medic
  is the one whose uber is on air, the push takes over at its start.
- **Covered kills.** A kill that a planned world shot on air already shows, both players within 35
  degrees of its view and 2200 units, keeps that shot on air.

## What a director step costs

On a game server, a director step runs on the main thread, whose frame lasts 15 milliseconds, and
every trace goes through the engine. The planned rigs make many traces, so their cost is bounded.
The bounds cap the worst case, which may still hold the server for a few frames; in practice the
99th percentile step stays under 8 ms (see [results](results.md#cost-of-a-director-step)).

- **The trace memo** remembers answers. Traces that meet the world alone (hull traces and
  `SolidBrushOnly` rays) are kept for the whole map, since the world does not move. Traces that also
  meet entities (`Visible` rays, which doors and moving brushes can block) are kept only within the
  step. About 55 percent of the planned rigs' traces are answered from the memo, and the median step
  sends none to the world.
- **The trace budget** (`stepTraceBudget`, 60000) bounds the traces one step sends to the world.
  Once it is spent, for the rest of the step:
  - no new jump or world spot is judged; a later step judges it;
  - a spot choice takes the best spot judged so far;
  - route searches stop;
  - the search for the map's chokes continues in a later step;
  - the plan is kept, or ends half a second ahead (`budgetNearSeconds`), which the next step sends
    before it plans again.
- **The route budget** (`stepRouteCells`, 40000) bounds the cells a step's route searches expand,
  the CPU work of a camera pressed against a wall.

No step of the recorded matches comes near either budget: at most 36601 traces and 20166 route
cells in one step, on one match's finely sampled timeline. The budgets therefore never change the
cut on those matches. In the [suite](tool/suite.md)'s third table, any number other than 0 in
`at budget`, `kept`, `shortened`, `deferred` or `stopped` means a budget changed the cut, and the
budget or the rig's cost needs a look.

The heaviest steps are route searches into space no search has traced yet, and the first judgment
of a jump's camera (up to 120 spots). The 99th percentile step sends about 2000 traces.

## Known weaknesses

- **Hidden subjects.** On the recorded matches, the subject is hidden from the camera for 8.3
  seconds per match on average, mostly in rollout (spawn doors, corners), jump, follow and push
  shots. A push camera starting behind the medic can stay put while the medic walks on. This is the
  main open quality issue.
- **Rig jumps on air.** Five in all eight matches together: wide rigs blocked behind walls with no
  route short enough.
- **Things traces do not hit.** Non-solid props, such as a beam in front of a camera, are not seen
  by any trace, so a spot behind one counts as open.
- **The `jumps` column of the suite's first table** is inflated for planned rigs. It counts the
  next shot's start pose on the same rig and every on-air pose that is not `usable`. A pose's
  `usable` has the causal rigs' meaning, which the push rig often fails: its spot often has a wall
  between it and the fight's center (74 percent of its poses on cp_sunshine). Use the second table's
  `jumps`.

## Tuning

Every tuning value of the planned rigs is a member of `PlanTuning` in
`core/include/director/plan_tuning.h`, with a comment explaining it. The names in parentheses on
this page are those members. Changing a value is one edit and a rebuild.

| What | Where |
|---|---|
| All tuning values and limits | `core/include/director/plan_tuning.h` |
| The planner: targets to a path within the limits, routes, cuts | `core/src/rig_planner.cpp` |
| Free space and routes | `core/src/free_space.cpp` |
| Replanning the shot on air, poses, rig indices | `core/src/planned_rigs.cpp` |
| Follow; wide and point; rollout; jump; push | `core/src/planned_follow.cpp`, `planned_world.cpp`, `planned_rollout.cpp`, `planned_jump.cpp`, `planned_push.cpp` |
| Which shot frames which situation, quality gates | `core/src/policy_shot_modes.cpp`, `policy_overviews.cpp`, `policy.cpp` |
| The trace memo | `core/include/director/trace_memo.h` |
| The rig measurements of `tf2-director rigs` and the suite | `lab/src/rig_metrics.cpp` |

Measure every change with the suite against a saved baseline, look at the matches that changed with
`view`, and watch them with `bake`. [Workflows: tune a
rig](workflows.md#tune-a-rig-and-check-for-regressions) walks through a complete change, and
[CONTRIBUTING.md](../CONTRIBUTING.md#changing-the-director) lists what a change must keep.
