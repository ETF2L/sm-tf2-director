# tf2-director timeline

Writes the timeline log of a SourceTV demo.

A game server running the director writes a timeline log next to every demo it records. Demos
recorded anywhere else, such as the demos of a league match, have none. `timeline` reads such a
demo and writes the log the director would have needed, so that any recorded match can be
[replayed](replay.md).

## Usage

```
tf2-director timeline DEMO [-o OUT] [--interval-ticks N] [--from-seconds S] [--to-seconds S] [-q]
```

| Option | Default | Meaning |
|---|---|---|
| `DEMO` | | The SourceTV demo (`.dem`) to read. |
| `-o OUT`, `--output OUT` | `DEMO` with `.timeline.jsonl` in place of `.dem`, next to the demo | The log to write. |
| `--interval-ticks N` | 33 (half a second at 66 ticks) | Ticks between two player and objective samples. 1 or more. |
| `--from-seconds S` | the demo's start | Start writing this many seconds after the demo's first tick. |
| `--to-seconds S` | the demo's end | Stop writing this many seconds after the demo's first tick. |
| `-q`, `--quiet` | | Print no summary. |

`timeline` needs no map and no TF2 installation.

## What it writes

The log has a `recording` line, then `fact`, `sample` and `objective` lines in the
[timeline log format](../timeline-log.md). Ticks are the demo's own ticks and the delay is 0.

Facts come from the demo's game events. Many SourceTV demos lack some of the events the director
needs; those facts are derived from the entities instead:

| Fact | Derived from, when the event is missing |
|---|---|
| `uber_deploy` | The medic's charge being released. |
| `medic_death` | `player_death` events whose victim is a medic. |
| `cap_start` | The capping team of the objective resource. |
| `round_active` | The round state. |
| `jump` | Soldier and blast-jumping demoman self damage. |

The derived jump facts match 97 percent of the game's own jump events in a live log, and find
nothing else. Kill facts also carry a `crit` field (1 for a full crit).

## Examples

Write the log of a whole demo next to it:

```sh
tf2-director timeline match.dem
```

```
map:      cp_badlands
ticks:    8868 to 12905 (4037 ticks, 61 s, interval 0.015000)
facts:    kill 6, damage 86, medic_death 1, round_start 1, round_active 1, jump 2
samples:  1476 players, 123 objective
sources:  uber_deploy derived, medic_death derived, cap_start derived, round_active derived, jump derived
players:  12
  client  2  user    3  I LIVE!
  client  3  user    4  trigger_hurt
  ...
written:  match.timeline.jsonl
```

The summary goes to standard error. `sources` tells which facts were derived from the entities
because the demo lacked their events.

Write only minutes 5 to 7 of a match, with samples every 4 ticks for a finer replay of the rigs:

```sh
tf2-director timeline match.dem -o fight.timeline.jsonl --interval-ticks 4 --from-seconds 300 --to-seconds 420
```

Convert a folder of demos without printing summaries:

```sh
for demo in demos/*.dem; do tf2-director timeline "$demo" -q; done
```

## See also

- [replay](replay.md), the next step after `timeline`.
- [The timeline log](../timeline-log.md), the format written.
