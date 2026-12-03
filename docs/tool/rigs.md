# tf2-director rigs

Measures how the camera rigs of a replay move.

A camera rig that moves too fast, turns too quickly, passes through a wall or loses sight of its
subject is hard to watch. `rigs` measures each of these for the rig on air and for all rigs, so a
rig change can be judged by numbers before anyone watches the result.

## Usage

```
tf2-director rigs REPLAY TIMELINE [--map MAP.bsp] [--game DIR] [--speed 600] [--turn 120] [--no-props] [--json]
```

| Option | Default | Meaning |
|---|---|---|
| `REPLAY` | | A replay output. |
| `TIMELINE` | | The timeline log the replay was made from. |
| `--map MAP.bsp` | found by the log's map name | The map to trace through. |
| `--game DIR` | `DIRECTOR_GAME`, else the build's default | The game directory of the maps and models. |
| `--speed U` | 600 | The speed limit in units per second. |
| `--turn D` | 120 | The turn limit in degrees per second. |
| `--no-props` | | Leave the map's static props out of the traces. |
| `--json` | | Print the numbers as JSON. |

## What it measures

Two columns: **on air** measures the rig of each rig shot while that shot is on air, and **all
rigs** measures every rig line of the replay. Every number is weighted by time, so it works with
any sampling interval. A segment longer than 1.5 seconds, or one that ends in a jump, counts as no
motion.

```
  rigs                             on air                                   all rigs
  rig shots on air                 22.8s                                    -
  measured                         22.8s                                    753.2s
  camera speed u/s (med/p95/max)   192 / 455 / 635                          189 / 432 / 8471
  look speed u/s (med/p95/max)     197 / 1205 / 1505                        244 / 1258 / 8262
  acceleration u/s2 (p95/max)      1514 / 4447                              929 / 15902
  turn rate deg/s (p95/max)        115 / 116                                112 / 261
  jumps                            0                                        33 (start 16, scene 13, blocked 4)
  over 600 u/s (count, time)       1, 0.2s                                  23, 19.7s
  over 120 deg/s (count, time)     0, 0.0s                                  46, 29.2s
  over either (count, time)        1, 0.2s                                  65, 48.3s
  world rigs over either           0, 0.0s                                  -
  camera inside solid              0.0s                                     -
  path blocked                     0.0s                                     -
  inside solid or blocked          0.0s                                     -
  subject hidden (of checked)      0.0s of 20.9s                            -
  traces                           1110 in 0.001s                           -
```

| Row | Meaning |
|---|---|
| `rig shots on air` | Total air time of the rig shots. |
| `measured` | The time the motion numbers cover: the segments between two rig lines of a rig, summed over the rigs. Under all rigs it can far exceed the match's length. |
| `camera speed`, `look speed` | How fast the camera and the point it looks at move: median, 95th percentile, maximum. |
| `acceleration` | How fast the camera's speed changes. |
| `turn rate` | How fast the view direction (camera to look point) turns. |
| `jumps` | Rig jumps, by cause: `start` (the rig started), `scene` (its subject moved too far to follow), `blocked` (its view got blocked). |
| `over ... (count, time)` | How many stretches went over the limit, and their total time. |
| `world rigs over either` | The same for the rigs that do not ride with a player (all but the follow rigs). A follow rig moves as fast as its player, so its time over the limits says little about the rig itself. |
| `camera inside solid` | Time the camera was inside a wall, tested with a box of 4 units. |
| `path blocked` | Time a wall lay between the camera's position and its previous one. |
| `subject hidden` | Time the shot's subject could not be seen from the camera, out of the time it was checked. |
| `traces` | How many traces the measurement made. |

The traced rows are measured on air only, at each rig line. A line's state holds until the
next line. The subject is the eyes of the shot's target, taken from the timeline's samples.

## Examples

Measure a replay on the map named in its timeline log:

```sh
tf2-director rigs match.timeline.jsonl.lab.jsonl match.timeline.jsonl
```

Measure against a stricter speed limit of 450 units per second:

```sh
tf2-director rigs match.timeline.jsonl.lab.jsonl match.timeline.jsonl --speed 450
```

Read the 95th percentile turn rate on air from the JSON:

```sh
tf2-director rigs match.timeline.jsonl.lab.jsonl match.timeline.jsonl --json | jq .on_air.turn_rate.p95
```

## JSON output

`--json` prints one object with these keys:

| Key | Holds |
|---|---|
| `limits` | The `speed` and `turn` limits measured against. |
| `air_seconds` | The rig shots' air time. |
| `on_air` | The on-air measurements: `seconds`, `speed`, `look_speed`, `acceleration` and `turn_rate` (each with `median`, `p95` and `max`), `jumps`, `jumps_by_cause`, and `over_speed`, `over_turn` and `over_either` (each with `count` and `seconds`). |
| `on_air_world` | The same for the world rigs alone. |
| `all` | The same for all rigs. |
| `traced` | `inside_solid_seconds`, `path_blocked_seconds`, `solid_or_blocked_seconds`, `subject_hidden_seconds`, `subject_checked_seconds`, `traces` and `trace_seconds`. |

## See also

- [The planned rigs](../planned-rigs.md), the limits the rigs are planned with.
- [compare](compare.md) and [view](view.md), which show the same measurements for two replays and
  on a map.
