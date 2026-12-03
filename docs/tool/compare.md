# tf2-director compare

Compares two cuts of the same match.

Two replays of one timeline log should agree where nothing was changed. `compare` shows where they
part: which shots differ, how far apart the rigs are, and how both cuts score. Use it to check a
game server's replay against the library's, or to see what a change did to one match in detail.

## Usage

```
tf2-director compare A B [--timeline T] [--map MAP.bsp] [--no-traces] [--speed 600] [--turn 120]
                         [--game DIR] [--no-props] [--json]
```

| Option | Default | Meaning |
|---|---|---|
| `A`, `B` | | Two replay outputs of the same timeline log. |
| `--timeline T` | | The timeline log both were made from. Gives the tick interval and the samples and facts the metrics need. |
| `--map MAP.bsp` | the timeline's map | The map the rig metrics trace through. |
| `--no-traces` | | Measure the rigs without traces, and do not look for the map. |
| `--speed U` | 600 | The rig speed limit in units per second. |
| `--turn D` | 120 | The rig turn limit in degrees per second. |
| `--game DIR` | `DIRECTOR_GAME`, else the build's default | The game directory of the maps and models. |
| `--no-props` | | Leave the map's static props out of the traces. |
| `--json` | | Print the comparison as JSON. |

Without `--timeline`, the tick interval is taken as 0.015 seconds, the metrics lack the samples and
facts, and the rig metrics are untraced unless `--map` is given. A side whose log holds no samples
and no facts gets the [metrics](metrics.md) warning on standard error, ending in
`give --timeline`. Pass `--timeline` whenever you have it.

## What it prints

**Shots.** The shots of both are aligned by broadcast tick:

- how many shots each side has, and how many fall on the same broadcast tick;
- how many of those are **identical** (same kind, target, second target, rig, camera and reason,
  duration within 0.01 seconds, score within 0.5);
- how many agree in kind and target;
- the share of air time on which both show the same kind and target;
- the first 10 broadcast ticks at which the two sides do not show the same shot, with each side's
  shot.

**Rigs.** For each rig index both sides sampled, at the ticks both sampled: the distance between
the two cameras and between the two look points (median, 95th percentile, maximum), how often
`usable` and `jumped` agree, and how many samples are over 32 units apart.

**Metrics.** Both sides' [metrics](metrics.md), side by side, then both sides'
[rig metrics](rigs.md), on air and for all rigs.

## Examples

Compare a replay with the causal rigs against one with the planned rigs:

```sh
tf2-director replay match.timeline.jsonl --causal -o causal.jsonl
tf2-director replay match.timeline.jsonl -o planned.jsonl
tf2-director compare causal.jsonl planned.jsonl --timeline match.timeline.jsonl
```

```
A: causal.jsonl
B: planned.jsonl
timeline: match.timeline.jsonl

shots
  A 14, B 14, at the same broadcast tick 10
  identical 8 (80.0%), same kind and target 10 (100.0%) of those at the same tick
  broadcast ticks without the same shot in both: 10
  air time A 62.2s, B 61.9s, either 62.4s; same kind and target on 65.2%
  first divergences:
    9684 (145.3s)
      A: first_person/hold target 3 target2 0 2.49s score 39.0 extend
      B: first_person/action target 3 target2 0 4.00s score 39.0 extend
    9854 (147.8s)
      A: fixed/round_start target 0 target2 0 camera 0 8.95s score 90.0
      B: none
    9956 (149.3s)
      A: none
      B: first_person/hold target 3 target2 0 1.03s score 39.0 extend
    10041 (150.6s)
      A: none
      B: rig/rollout target 2 target2 0 rig 106 9.65s score 90.0
  ...

rigs (distances in units: median / p95 / max)
    rig  samples  origin                   look                       usable   jumped  over 32
      0      113  0.0 / 0.0 / 0.0          0.0 / 0.0 / 0.0            100.0%   100.0%        0
      2      100  0.0 / 0.0 / 0.0          0.0 / 0.0 / 0.0            100.0%   100.0%        0
  ...
```

Here the round start shows the difference between the two families of rigs: the causal director
cut to a map camera at broadcast tick 9854, the planned one to the rollout rig (106) shortly after.
The causal rigs themselves are identical in both, since both replays step them the same way.

Compare a game server's replay of a match with the library's, the parity check of the extension:

```sh
tf2-director replay match.timeline.jsonl -o match.lab.jsonl
tf2-director compare match.timeline.jsonl.replay.jsonl match.lab.jsonl --timeline match.timeline.jsonl
```

Compare without loading the map, for a quick look at the shots only:

```sh
tf2-director compare a.jsonl b.jsonl --timeline match.timeline.jsonl --no-traces
```

## JSON output

`--json` prints one object with these keys:

| Key | Holds |
|---|---|
| `a`, `b`, `timeline`, `tick_interval` | The inputs. |
| `shots` | The shot comparison: the shot counts `a` and `b`, `aligned`, `identical`, `same_kind_and_target`, `air_ticks`, `air_agreement`, `divergences`, and `first_divergences`, each with the broadcast tick and both sides' shot. |
| `rigs` | One entry per rig index: `rig`, `samples`, `origin` and `look` distances (`median`, `p95`, `max`), `usable_agreement`, `jumped_agreement`, `origin_divergences` and `first_origin_divergences`. |
| `metrics` | Both sides' [metrics](metrics.md#examples), under `a` and `b`. |
| `rig_metrics` | Both sides' [rig metrics](rigs.md#json-output), under `a` and `b`. |

## See also

- [view](view.md) with `--compare`, which shows both cuts on a map with their disagreements marked.
- [Workflows: check a server against the
  library](../workflows.md#check-a-game-servers-cut-against-the-library).
