# The timeline log

The timeline log is the file format everything in this project shares. The director writes one
next to every SourceTV demo it records, `tf2-director timeline` writes one from any demo, and every
replay reads one and writes its result in the same format. If you want to analyse a cut with your
own scripts, this page is the reference.

## Contents

- [Files and names](#files-and-names)
- [Line format](#line-format)
- [`recording` lines](#recording-lines)
- [`fact` lines](#fact-lines)
- [`sample` lines](#sample-lines)
- [`objective` lines](#objective-lines)
- [`shot` lines](#shot-lines)
- [`rig` lines](#rig-lines)
- [Numbers and their precision](#numbers-and-their-precision)
- [What a reader accepts](#what-a-reader-accepts)
- [Working with logs from the shell](#working-with-logs-from-the-shell)

## Files and names

| File | Written by | Holds |
|---|---|---|
| `match.timeline.jsonl` | The director on a game server, next to `match.dem` | `recording`, `fact`, `sample`, `objective`, `shot` and `rig` lines |
| `match.timeline.jsonl` | `tf2-director timeline match.dem` | `recording`, `fact`, `sample` and `objective` lines |
| `match.timeline.jsonl.replay.jsonl` | The plugin's `replay` command on a game server | `rig` and `shot` lines |
| `match.timeline.jsonl.lab.jsonl` | `tf2-director replay` | `rig` and `shot` lines |

The last two are **replay outputs**. They hold only what the replay decided; the facts and samples
it decided from stay in the timeline log. Commands that measure a replay output, such as `metrics`
and `rigs`, therefore take the timeline log as a second argument.

## Line format

Every line is one JSON object, and its `type` field says what it is. Every line has a `tick`. Here
is the start of a timeline log the director wrote on a test server:

```json
{"type":"recording","tick":8867,"delay":10.0,"tick_interval":0.014999,"map":"cp_badlands","file":"demos/e2e-director.dem"}
{"type":"objective","tick":8868,"contested":2,"frontline":2,"round_active":true,"owners":[3,3,2,2,2,0,0,0],"capping":[0,0,0,0,0,0,0,0]}
{"type":"sample","tick":8868,"client":3,"origin":[-1301,-618,192],"health":150,"team":2,"class":5,"alive":true,"healers":0,"uber":1.00,"angles":[15.5,170.6],"ground":true}
{"type":"fact","tick":11439,"kind":"kill","actor":13,"affected":12,"amount":11,"point":-1,"team":3,"custom":0}
```

Lines appear in the order they were written, which is roughly tick order. A reader must not rely on
strict order: facts and samples that arrive late are written when they arrive.

## `recording` lines

Written once, when the recording starts.

| Field | Type | Meaning |
|---|---|---|
| `tick` | int | Server tick the recording started at. |
| `delay` | float | `tv_delay` in seconds. 0 in logs written by `tf2-director timeline`. |
| `tick_interval` | float | Seconds per server tick, 0.015 on a 66 tick server. |
| `map` | string | The map's name, without `.bsp`. The tool finds the map file by it. |
| `file` | string | The demo the log belongs to. |

A server writes the tick interval as `0.014999`, because SourceMod truncates digits instead of
rounding them (see [Numbers and their precision](#numbers-and-their-precision)).

## `fact` lines

One per game event.

| Field | Type | Meaning |
|---|---|---|
| `kind` | string | The kind of event, see below. |
| `actor` | int | The client who acted, 0 for none. |
| `affected` | int | The client acted on, 0 for none. |
| `amount` | int | A number whose meaning depends on the kind. |
| `point` | int | Control point index, -1 for none. |
| `team` | int | Team number, see [`sample` lines](#sample-lines). |
| `custom` | int | `kill`: the game's `customkill` value (1 is a headshot, 2 a backstab). Otherwise 0. |
| `crit` | int | Only in logs written by `tf2-director timeline`: 1 for a kill by a full crit, else 0. |

| Kind | Meaning |
|---|---|
| `kill` | `actor` killed `affected`. `amount` is the assister, or 0. `team` is the killer's team. |
| `damage` | `actor` damaged `affected` by `amount` health. |
| `uber_deploy` | `actor`, a medic, deployed an uber on `affected`. |
| `medic_death` | `actor` killed `affected`, a medic. `amount` is the medic's charge in percent. |
| `cap_start` | `team` started capturing `point`. `amount` is the number of cappers. |
| `cap_blocked` | `actor` blocked a capture of `point`. |
| `captured` | `team` captured `point`. |
| `round_start` | A round started (players frozen in spawn). |
| `round_active` | The round went live. |
| `round_win` | `team` won the round. |
| `jump` | `actor` rocket jumped or sticky jumped. |

## `sample` lines

One per player, twice a second.

| Field | Type | Meaning |
|---|---|---|
| `client` | int | Client index, 1 to 101. |
| `origin` | [x, y, z] | Position of the player's feet, in whole units. |
| `health` | int | Current health. |
| `team` | int | 0 unassigned, 1 spectator, 2 RED, 3 BLU. |
| `class` | int | 1 scout, 2 sniper, 3 soldier, 4 demoman, 5 medic, 6 heavy, 7 pyro, 8 spy, 9 engineer, 0 unknown. |
| `alive` | bool | Whether the player is alive. |
| `healers` | int | How many medics heal the player. |
| `uber` | float | Uber charge, 0.00 to 1.00. Always 0 for players who are not medics. |
| `angles` | [pitch, yaw] | Where the player looks, in degrees. |
| `ground` | bool | Whether the player stands on the ground. |

## `objective` lines

The control points, twice a second. Points are numbered from 0, and the arrays always hold eight
entries, one per possible point.

| Field | Type | Meaning |
|---|---|---|
| `contested` | int | The point being fought over, -1 for none. |
| `frontline` | int | The point at the front line, -1 for none. |
| `round_active` | bool | Whether the round is live. |
| `owners` | [8 ints] | Each point's owner team (0 for none, 2 RED, 3 BLU). |
| `capping` | [8 ints] | The team capturing each point, 0 for none. |

## `shot` lines

One per decision that put a shot on air (a cut or an extend). A replay output has them too.

```json
{"type":"shot","tick":0,"broadcast_tick":10041,"kind":"rig","target":2,"target2":0,"camera":-1,"rig":106,"position":[0,0,0],"angles":[0,0],"fov":90,"duration":9.65,"reason":"rollout","score":90.0,"event_tick":9984,"extend":false}
```

| Field | Type | Meaning |
|---|---|---|
| `tick` | int | The server tick the line was written at. 0 in the outputs of `tf2-director`. |
| `broadcast_tick` | int | The broadcast tick the shot was decided for. |
| `kind` | string | `first_person`, `chase`, `fixed` or `rig`. |
| `target` | int | The player shown, 0 for none. |
| `target2` | int | A chase shot's second player, 0 for none. |
| `camera` | int | A fixed shot's map camera index, -2 for a computed camera, -1 for none. |
| `rig` | int | A rig shot's [rig index](how-it-works.md#rig-indices), -1 for none. |
| `position` | [x, y, z] | A fixed shot's camera position. |
| `angles` | [pitch, yaw] | A fixed shot's camera angles. |
| `fov` | int | A fixed shot's field of view. |
| `duration` | float | Seconds the shot is planned to last. |
| `reason` | string | Why the shot was chosen, such as `kill` or `rollout`. |
| `score` | float | The score the shot won with. |
| `event_tick` | int | The tick of the fact the shot frames, 0 for fillers. |
| `extend` | bool | True when the shot only held the view already on air. |

A shot is on air from its `broadcast_tick` until the next shot starts.

## `rig` lines

Where a rig's camera was and what it looked at.

```json
{"type":"rig","tick":10041,"rig":106,"origin":[-379.0,-4478.7,287.9],"look":[-672.0,-4512.0,260.0],"usable":true,"jumped":true,"cause":1}
```

| Field | Type | Meaning |
|---|---|---|
| `rig` | int | The [rig index](how-it-works.md#rig-indices). |
| `origin` | [x, y, z] | The camera's position. |
| `look` | [x, y, z] | The point the camera looks at. |
| `usable` | bool | Whether the rig sees its subject and is not inside geometry. |
| `jumped` | bool | Whether the rig teleported since its previous line. |
| `cause` | int | Why it jumped: 0 no jump, 1 the rig started, 2 its subject moved too far to follow, 3 its view got blocked. |

Causal rigs (0 to 102) write a line for every running rig twice a second, with positions in whole
units. Planned rigs (103 to 108) write the poses of the shot on air every 4 ticks, from the moment
they went on air, with one decimal.

## Numbers and their precision

The format is the SourcePawn plugin's, and the library writes it byte for byte the way the plugin
did. That has two consequences for readers:

- Floats are written with a fixed number of digits, and the digits are **truncated**, not rounded.
  0.015 written with six digits becomes `0.014999`, and 4.7949998 with two becomes `4.79`.
- A line's body, without its braces, is cut at 511 bytes. No line the director writes comes close.

## What a reader accepts

A log may be damaged or crafted, so the library's reader checks every value before the director
uses it:

| Value | Accepted range | Otherwise |
|---|---|---|
| A line's `tick` | 0 to 2^30 | The line is skipped. |
| `tick_interval` | 0.001 to 0.1 seconds | The default is kept. |
| `delay` | 0 to 300 seconds | The default is kept. |
| A sample's `client` | 1 to 101 | The line is skipped. |
| A sample's `origin` | each coordinate within 65536 units of 0 | Read as 0, 0, 0. |
| A sample's `team` and `class` | the values in the table above | Read as 0. |
| An objective's points and teams | -1 to 7, and 0 to 3 | Mapped to none. |

A line that is not a JSON object is skipped. `tf2-director replay` prints how many lines it skipped
and how many values it ignored, when there were any.

The tool's measuring commands (`suite`, `metrics`, `rigs`, `compare`, `view` and `bake`) are
stricter. They stop with an error on a tick outside 0 to 2^30, a tick interval outside 0.001 to 0.1
seconds or a position more than 65536 units from the origin.

## Working with logs from the shell

Because every line is a JSON object, `jq` and `grep` work well on timeline logs. Some examples:

```sh
# Every cut of a replay (extends left out), as broadcast tick, kind and reason
jq -r 'select(.type == "shot" and (.extend | not)) | "\(.broadcast_tick) \(.kind) \(.reason)"' match.timeline.jsonl.lab.jsonl

# How many kills the log holds
grep -c '"kind":"kill"' match.timeline.jsonl

# The path of the planned rollout rig
jq -c 'select(.type == "rig" and .rig == 106) | [.tick, .origin]' match.timeline.jsonl.lab.jsonl

# The map a log was recorded on
jq -r 'select(.type == "recording") | .map' match.timeline.jsonl
```

## See also

- [timeline](tool/timeline.md), which writes a log from a demo.
- [replay](tool/replay.md), which reads one and writes a replay output.
- [How the director works](how-it-works.md), what facts, samples, shots and rigs are.
