# tf2-director replay

Replays a timeline log through the director and writes the cut it makes.

A replay is the director's decision process run again over a recorded match: the rigs are stepped
over the recorded samples, then the cut policy runs four times a second over the whole match. It is
the same replay the plugin's `replay` command runs on a game server, but on your desktop, with the
map's BSP file standing in for the engine.

## Usage

```
tf2-director replay TIMELINE [--map MAP.bsp] [--game DIR] [-o OUT.jsonl] [-q] [--no-props] [--causal]
```

| Option | Default | Meaning |
|---|---|---|
| `TIMELINE` | | The timeline log to replay. |
| `-o OUT`, `--output OUT` | `TIMELINE.lab.jsonl` | The replay output to write. |
| `--map MAP.bsp` | found by the log's map name | The map. See [maps and the game directory](README.md#maps-and-the-game-directory). |
| `--game DIR` | `DIRECTOR_GAME`, else the build's default | The game directory the static props' models are read from. |
| `--no-props` | | Leave the map's static props out of the traces: for maps whose prop models are not installed, or to see how much the props change the cut. |
| `--causal` | | Use the causal rigs instead of the planned rigs. |
| `-q`, `--quiet` | | Print no summary. |

## What it writes

The output holds `rig` and `shot` lines in the [timeline log format](../timeline-log.md#shot-lines),
the same format the plugin's replay writes. The `tick` of every shot line is 0, since there is no
server.

Rig shots go on the planned rigs. Their poses are written as rig lines of rigs 103 to 108, every 4
ticks while they are on air. With `--causal`, rig shots stay on the causal rigs and the replay
makes the decisions of the original SourcePawn director.

## Examples

Replay a match with the default planned rigs:

```sh
tf2-director replay match.timeline.jsonl
```

```
replayed ticks 8868-12901 of match.timeline.jsonl on /srv/tf2/tf/maps/cp_badlands.bsp (97 facts, 1476 samples, 123 objective samples): 9 cuts, 113 rig samples, written to match.timeline.jsonl.lab.jsonl
load 0.54s, rigs 0.05s, policy 0.05s
planned rigs: 49355 traces, 39520 more answered from the memo; at most 21138 in a director step (budget 60000), 0 steps at the budget
```

The first line says what was read and how many cuts were made. The second line gives the time
spent loading the map, stepping the causal rigs and running the policy. The third line, shown only
with planned rigs, says how much tracing the planned rigs did:

- `traces` were sent to the world, and `more answered from the memo` were answered from the trace
  memo, the planned rigs' memory of earlier answers, without tracing again.
- `at most ... in a director step` is the heaviest step. A step on a game server may spend at most
  the `budget`; see [what a director step costs](../planned-rigs.md#what-a-director-step-costs).
- `steps at the budget` should be 0. Any other number means the budget changed the cut.

If the log had lines or values out of range, a further line says how many were skipped or
ignored.

Replay the same match with the causal rigs, into a file of its own:

```sh
tf2-director replay match.timeline.jsonl --causal -o match.causal.jsonl
```

Replay a log whose map is not installed under its own name, without the static props:

```sh
tf2-director replay match.timeline.jsonl --map ~/maps/cp_process_f12.bsp --no-props
```

## Limits

A timeline log whose ticks span more than a day is refused, since replaying it would take hours. No
real match comes close; such a log is damaged.

## See also

- [metrics](metrics.md), [rigs](rigs.md) and [view](view.md) to look at the result.
- [compare](compare.md) to compare it with another replay of the same match.
- [suite](suite.md) to replay many matches at once.
