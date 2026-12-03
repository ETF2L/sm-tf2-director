# tf2-director metrics

Measures what irritates viewers in a cut.

A cut can be wrong in ways that are easy to count: it cuts too often, it lingers on dead players,
it hops back and forth, or it misses the kills. `metrics` counts these for one cut, so two versions
of the director can be compared by numbers rather than by watching both.

## Usage

```
tf2-director metrics LOG [TIMELINE] [--json]
```

| Option | Meaning |
|---|---|
| `LOG` | A timeline log written live (its shots are measured) or a replay output. |
| `TIMELINE` | For a replay output: the timeline log it was made from. |
| `--json` | Print the numbers as JSON. |

A replay output holds only shots and rigs. Without `TIMELINE`, `metrics` does not know when players
died or which kills happened: time on dead players then reads 0, and the `kills framed` line is
left out. When the logs hold no samples and no facts, `metrics` warns on standard error:

```
warning: match.timeline.jsonl.lab.jsonl holds no samples or facts, so the time on dead players reads zero and the kills framed are not measured; give the TIMELINE it was made from
```

Always pass the timeline log with a replay output.

The last cut has no end to measure its length by, so a log with a single cut is an error. A log
without any cut gives zeros.

## The numbers

```
cuts 9 over 1.0 min = 9.1/min
shot length median 6.9s, under 2s: 0 (0%), longest 17.6s
on a dead player: 2.9s (5.0%), runs over 1.6s: 1 [(1.7, 'medic_death', 'rig', 3, 184)]
back and forth within 10s: 0, longest first person run: 4, rig shots across a rig jump or lost view: 1
kills framed: 5/6 (83%)
kinds: first_person/kill 4, first_person/action 2, rig/rollout 2, rig/medic_death 1
```

| Line | Meaning |
|---|---|
| `cuts` | The number of cuts (extends do not count) and cuts per minute. |
| `shot length` | Median shot length, how many shots were under 2 seconds, and the longest. A shot lasts from its cut to the next cut. |
| `on a dead player` | Air time on a player who was dead, and its share. Fixed shots do not count. |
| `runs over 1.6s` | Each shot that stayed on a dead player for over 1.6 seconds, as (seconds dead, reason, kind, target, broadcast time in seconds). |
| `back and forth within 10s` | Cuts from player A to player B and back to A within 10 seconds. |
| `longest first person run` | The most first person shots in a row. |
| `rig shots across a rig jump or lost view` | Rig lines within rig shots that jumped or could not see their subject. |
| `kills framed` | Kills that a shot was cut for (a shot whose `event_tick` is the kill's tick). |
| `kinds` | How many shots of each kind and reason. |

The format repeats the output of the plugin's former `shot-metrics.py` script, including the
Python style list of dead runs, so older measurements stay comparable.

## Examples

Measure a replay, with its timeline log:

```sh
tf2-director metrics match.timeline.jsonl.lab.jsonl match.timeline.jsonl
```

Measure the cut a server made live. The live timeline log has both the shots and the samples, so
no second file is needed:

```sh
tf2-director metrics match.timeline.jsonl
```

Get the share of kills framed of a replay, for a script:

```sh
tf2-director metrics match.timeline.jsonl.lab.jsonl match.timeline.jsonl --json | jq .shown_kills_percent
```

```
83.33333333333333
```

The JSON has the fields `cuts`, `total_ticks`, `minutes`, `cuts_per_minute`, `median_length`,
`short_shots`, `short_percent`, `longest_length`, `dead_seconds`, `dead_percent`, `dead_runs`,
`back_and_forth`, `longest_first_person_run`, `rig_jumps`, `kills`, `shown_kills`,
`shown_kills_percent` and `kinds`.

## See also

- [rigs](rigs.md) for how the camera rigs moved.
- [suite](suite.md), which prints these numbers for many matches at once.
