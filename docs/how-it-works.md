# How the director works

This page explains the ideas the rest of the documentation builds on: the broadcast tick, the
director step, facts and samples, shots, and camera rigs. Read it once before the command line tool
or the extension pages; they use these words without explaining them again.

## Contents

- [The lookahead: why a SourceTV director can see the
  future](#the-lookahead-why-a-sourcetv-director-can-see-the-future)
- [What the director knows: facts and samples](#what-the-director-knows-facts-and-samples)
- [The director step](#the-director-step)
- [Shots](#shots)
- [How a shot is chosen](#how-a-shot-is-chosen)
- [Camera rigs](#camera-rigs)
- [Causal and planned rigs](#causal-and-planned-rigs)
- [Rig indices](#rig-indices)
- [The world: traces](#the-world-traces)
- [The timeline log and replays](#the-timeline-log-and-replays)
- [Glossary](#glossary)

## The lookahead: why a SourceTV director can see the future

SourceTV spectators watch the match `tv_delay` seconds late. Competitive servers run with a delay
of 10 to 90 seconds so that spectators cannot help one team. Whatever the spectators see next has
already happened on the server.

The director uses that delay as a lookahead. It decides what spectators see at the **broadcast
tick**, the server tick that is reaching them right now, while it already knows everything up to
the **live tick**, the server's present:

```
live tick = broadcast tick + tv_delay (in ticks)
```

With a 10 second delay the director knows of a kill 10 seconds before spectators see it. It can cut
to the killer two seconds before the shot is fired, rather than after the victim is dead.

## What the director knows: facts and samples

The director does not read the game itself. Whoever drives it feeds it three kinds of records,
each stamped with the server tick it happened at:

- **Facts** are game events: `kill`, `damage`, `uber_deploy`, `medic_death`, `cap_start`,
  `cap_blocked`, `captured`, `round_start`, `round_active`, `round_win` and `jump` (a rocket or
  sticky jump).
- **Player samples** describe every player twice a second: position, health, team, class, whether
  they are alive, how many medics heal them, their uber charge, where they look and whether they
  stand on the ground.
- **Objective samples** describe the control points twice a second: which point is contested,
  which is the front line, whether the round is active, and each point's owner and capping team.

The director keeps them in its **stores**, one for each kind. It also needs the map: its observer
cameras (`info_observer_point` entities) and where its control points stand. Facts and samples older
than 10 seconds behind the broadcast tick are dropped, because no decision looks further back.

## The director step

The director decides four times a second. One such decision is a **director step**, and every
step ends in one of three **decisions**:

| Decision | Meaning |
|---|---|
| `Keep` | The shot on air stays. Nothing is broadcast. |
| `Extend` | The same view is sent again and held longer. Spectators see no cut. |
| `Cut` | A different shot goes on air. |

The word **cut** has a second meaning, as in "a director's cut": the whole sequence of shots of a
match. "Nine cuts" counts changes of shot; "the planned cut" or "compare two cuts" means two
whole sequences.

A step for a broadcast tick reads every fact and sample up to the live tick. Its result is a
**shot**: the instruction for what spectators should see from that broadcast tick on.

## Shots

A shot has a kind, a target, a duration and a reason. There are four kinds:

| Kind | Spectators see |
|---|---|
| `first_person` | Through the eyes of the target player. |
| `chase` | The target player from behind, optionally looking towards a second player. |
| `fixed` | A still camera: one of the map's observer cameras or one the director computed. |
| `rig` | A moving camera: one of the camera rigs described below. |

The **reason** records why the shot was chosen, for example `kill`, `air_kill`, `medic_death`,
`uber`, `push`, `rollout`, `round_start`, `captured`, `fight_overview`, `point_overview`,
`establishing`, `action`, `hold` or `idle`. It appears in every shot line of the timeline log and
in the tool's reports.

SourceTV shows a shot through director commands, the `hltv_chase` and `hltv_fixed` game events. A
rig shot is a chase shot on two invisible entities: the camera entity, and a look entity that the
camera points at.

## How a shot is chosen

The rules of the **cut policy** come from the SourcePawn director that this library replaced. In
short:

- **Forced shots** frame an event that is about to reach spectators. They are cut a lead time
  before the event (2 seconds by default, varied per event) and may interrupt the shot on air.
- **Fillers** run when nothing is forced and the shot on air has ended. Every alive player is scored
  by what they will do over the next seconds, and the best one is shown.
- **Overviews** compete with the fillers: a wide shot of a team fight, or a view of the contested
  point when nothing has happened for a while.

Candidates carry a priority. A higher priority interrupts a lower one:

| Priority | Candidate |
|---|---|
| 150 | Uber deploy |
| 120 | Medic death |
| 110 | A team's push through a choke (planned rigs only) |
| 100 | Kill |
| 90 | Round start |
| 80 | Capture start, block or capture |
| 70 | Fight overview |
| 60 | Establishing shot of the contested point |

Further rules keep the cut calm. No shot stays on a dead player, a player who keeps fragging keeps
the camera, recently shown players lose score, and a shot is held at least the shortest shot
length (4 seconds by default) unless an event forces a cut. The plugin's documentation,
[how shots are chosen](https://github.com/ETF2L/plugins/blob/master/etf2l-director/docs/shots.md),
describes every rule and the settings that tune them.

## Camera rigs

A **camera rig** is a moving camera made from two invisible entities: a camera entity and a look
entity. SourceTV clients smooth the movement of entities between snapshots, but they do not smooth
director commands. A camera built from entities therefore glides, where a fixed camera sent again
and again would jump from snapshot to snapshot.

A rig moves within speed and turn limits, keeps a distance from walls and checks that it can see
its subject. A rig **jumps** (teleports) only when it has to: when it starts, when its subject has
moved too far to follow, or when its view is blocked. The director leaves a rig shot before the rig
jumps, so spectators do not see the jump.

## Causal and planned rigs

The library has two families of rigs. The planned rigs setting chooses which one rig shots use: it is
`plannedRigs` in the extension's `TF2Director_SetSettings`, and the tool's `--causal` option turns it
off.

**Causal rigs** react to the present, tick by tick, like a camera operator who sees only what is
happening now. They are the rigs of the original SourcePawn director, ported unchanged. With
planned rigs switched off, the library makes the same decisions as that director, which makes them
the reference for parity checks.

**Planned rigs** are planned from the known future. At every director step the shot on air is
planned up to 10 seconds ahead, from the facts and samples known up to the live tick. A planned
camera can therefore start moving before a player turns a corner, fly a smooth path around walls,
and stay inside its limits. Planned rigs are the default.

There are six planned rig types:

| Type | Frames |
|---|---|
| Follow | One player, over the shoulder. |
| Wide | The team fight from a distance. |
| Point | A control point, from low behind the capturing team. |
| Rollout | A team's way out of spawn at the start of a round. |
| Jump | A blast jump, from the side. |
| Push | A team's push through a choke onto the enemy, led by the medic. |

[The planned rigs](planned-rigs.md) describes each type, its limits and how much work a step may
spend on them.

## Rig indices

Every rig has an index. Shots, rig lines in the timeline log and the extension's natives name rigs
by it:

| Index | Rig | Family |
|---|---|---|
| 0 | Wide rig | causal |
| 1 to 101 | Follow rig of client 1 to 101 | causal |
| 102 | Point rig | causal |
| 103 | Planned follow | planned |
| 104 | Planned wide | planned |
| 105 | Planned point | planned |
| 106 | Planned rollout | planned |
| 107 | Planned jump | planned |
| 108 | Planned push | planned |

In SourcePawn these are `RIG_WIDE` (0), `RIG_POINT` (`MAXPLAYERS + 1`), `RIG_COUNT`
(`MAXPLAYERS + 2`, 103) and `PLANNED_RIG_FIRST` (`RIG_COUNT`). SourceMod 1.12 defines `MAXPLAYERS`
as 101.

Each planned rig has two **entity pairs**, two sets of camera and look entity. A **scene** is what a
planned shot frames, such as one player's follow or one push; it can span several shots in a row.
A new scene takes the pair the previous scene of the same type did not use, so a cut never moves
the entities spectators are looking at.

## The world: traces

The director needs to know where walls are: whether a camera can see a player, whether a path is
blocked, whether a spot has room. It asks a **world** for traces, rays and boxes swept through the
map.

On a game server the extension answers with the engine's own traces (`IEngineTrace`). Offline, the
library reads the map's BSP file and traces its brushes, displacements and static props itself.
The two agree on nearly every trace the director makes, which is why a match replayed on a desktop
gives the cut the server would have given. [Results](results.md) lists how close the two come.

## The timeline log and replays

While SourceTV records a demo, the director writes a **timeline log** next to it: every fact,
sample and objective sample it was fed, and every shot it put on air. A **replay** reads such a log
back and runs a fresh director over it, producing a new cut of the same match.

Replays are how the director is developed and measured. A whole 20 minute match replays in one to
two seconds on a desktop, so a change to the cut policy or a rig can be tried on many recorded
matches before it goes near a server. See [the timeline log](timeline-log.md) for the file format.

## Glossary

| Term | Meaning |
|---|---|
| Broadcast tick | The server tick spectators are seeing right now. |
| Live tick | The server's present: the broadcast tick plus `tv_delay`. |
| Lookahead | What the director knows beyond the broadcast tick: up to `tv_delay` seconds. |
| Pre-roll | How far ahead of the broadcast tick the plugin decides, 0.25 seconds by default, so planned rigs are in place before the cut. |
| Director step | One decision, four times a second. |
| Fact | A game event the director is fed. |
| Sample | A player's or the objective's state, twice a second. |
| Shot | What spectators see from a broadcast tick on. |
| Forced shot | A shot that frames an event and may interrupt the shot on air. |
| Filler | A shot chosen by scoring players when nothing is forced. |
| Rig | A moving camera made from a camera entity and a look entity. |
| Causal rig | A rig that reacts to the present. |
| Planned rig | A rig planned from the known future. |
| Rig jump | A rig teleporting instead of gliding. |
| Timeline log | The JSON lines file the director writes next to a demo. |
| Replay | A fresh director run over a timeline log. |
| Golden replays | The original SourcePawn director's replays of eight recorded matches, the reference for parity. |
| Cut | A change from one shot to another; also the whole sequence of shots of a match. |
| Stores | The director's memory of facts, player samples, objective samples and rig samples. |
| Subject | The player or point a shot or rig frames. |
| Usable | A rig sample that sees its subject and is not inside a wall. |
| World rig | A rig that does not ride with a player: every rig except the follow rigs. |
| Scene | What a planned shot frames, such as one player's follow or one push. Can span several shots. |
| Entity pair | A camera entity and its look entity. Each planned rig has two. |
| Choke | A narrow passage between control points, where the push rig looks for pushes. |
| Trace | A ray or box swept through the map to find walls. |
| Trace memo | The planned rigs' memory of earlier trace answers, so a repeated trace costs nothing. |
| Units, u/s | Hammer units, the game's distance unit (a standing player is 82 units tall), and units per second. |
| Replay output | The rig and shot lines a replay writes. The tool names it `TIMELINE.lab.jsonl` ("lab" is the tool's internal name), the plugin `TIMELINE.replay.jsonl`. |

## See also

- [Workflows](workflows.md), the project's tasks from start to finish.
- [The command line tool](tool/README.md), to replay and measure matches.
- [The extension guide](extension.md), to run the director on a server.
