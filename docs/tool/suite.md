# tf2-director suite

Replays every recorded match of a directory in parallel and measures every cut.

The suite is the regression test of the director. One match tells little about a change to the
cut policy or a rig; the suite replays all of them in a few seconds and prints the numbers that
matter side by side. Saved once as a baseline, it shows exactly what a change made better or worse.

## Usage

```
tf2-director suite [DIRECTORY] [--out DIR] [-j JOBS] [-b BASELINE.json] [--save RESULT.json]
                   [--speed 600] [--turn 120] [--game DIR] [--no-props] [--causal]
```

| Option | Default | Meaning |
|---|---|---|
| `DIRECTORY` | see below | The directory whose `*.timeline.jsonl` files are replayed. |
| `--out DIR` | `suite-out` | Where each match's replay output is written. |
| `-j JOBS`, `--jobs JOBS` | one per CPU core | How many matches are replayed at once, 1 to 1024. |
| `-b FILE`, `--baseline FILE` | | A saved run to print every change against. |
| `--save FILE` | | Save this run's numbers as JSON, for a later `--baseline`. |
| `--speed U` | 600 | The rig speed limit in units per second. |
| `--turn D` | 120 | The rig turn limit in degrees per second. |
| `--game DIR` | `DIRECTOR_GAME`, else the build's default | The game directory of the maps and models. |
| `--no-props` | | Leave the maps' static props out of the traces. |
| `--causal` | | Use the causal rigs instead of the planned rigs. |

Without `DIRECTORY`, the suite uses `DIRECTOR_SUITE`. Without that, it uses the recorded matches of
the etf2l-director plugin, set when the tool is built: `golden-planned/` for planned rigs and
`golden/` with `--causal`. See [the regression suite](../../CONTRIBUTING.md#the-regression-suite)
for where these come from. When that default directory does not exist, the suite stops with an
error that says so.

The maps are found by each log's map name, as for [replay](replay.md). Every map must be installed.

## The tables

The suite prints up to three tables, one row per match and a row of means.

**The cut.** The viewer metrics of [metrics](metrics.md) for each match:

| Column | Meaning |
|---|---|
| `cuts/min` | Cuts per minute. |
| `median s` | Median shot length in seconds. |
| `short %` | Share of shots under 2 seconds. |
| `dead %` | Share of air time on a dead player. |
| `b&f` | Cuts back and forth between the same players within 10 seconds. |
| `fp run` | The longest run of first person shots. |
| `jumps` | Rig shots across a rig jump or a lost view (inflated for planned rigs, see below). |
| `kills shown %` | Share of kills framed by a shot. |
| `same shots %` | Share of shots identical to the plugin's own replay, when it lies next to the log. |
| `same air %` | Share of air time showing the same as the plugin's replay. |
| `time` | Seconds the replay took. |

The two `same` columns need the plugin's replay output next to the timeline log, named
`*.timeline.jsonl.replay.jsonl`. Without it they show `-`.

For planned rigs, this table's `jumps` is inflated: it also counts every on-air pose that is not
`usable` and the start of each next shot on the same rig. Use the second table's `jumps` instead.

**The rigs on air.** How the rig shots moved, as [rigs](rigs.md) measures them:

| Column | Meaning |
|---|---|
| `air s` | Seconds rig shots were on air. |
| `speed p95`, `turn p95` | 95th percentile of the camera's speed and turn rate. |
| `over limit s` | Seconds over `--speed` or `--turn`. |
| `world over s` | The same for the rigs that do not ride with a player: every rig except the causal follow rigs 1 to 101 and the planned follow rig 103. |
| `solid s` | Seconds the camera was inside solid or its path was blocked. |
| `hidden s` | Seconds the shot's subject was hidden from the camera. |
| `jumps` | Rig jumps on air. This is the jump count to trust for planned rigs. |
| `time` | Seconds the rig measurement took. |

**The planned rigs' traces.** Only without `--causal`. How much tracing each match's director steps
did, against the trace budget a step may spend on a game server:

| Column | Meaning |
|---|---|
| `steps` | Director steps. |
| `traces` | Traces sent to the world. |
| `memo` | Traces answered from earlier results. |
| `max step` | Traces of the heaviest step. |
| `at budget` | Steps that spent the whole budget. |
| `kept`, `shortened`, `deferred`, `stopped` | Work the budget left out: plans kept or shortened, judgments deferred, route searches stopped. |

`at budget`, `kept`, `shortened`, `deferred` and `stopped` should all be 0. Any other number means
the budget changed the cut, and the budget or the rig's cost needs a look.

## Examples

Save the current state as a baseline, then compare against it after a change:

```sh
tf2-director suite --save baseline.json
# ... change something and rebuild ...
tf2-director suite -b baseline.json
```

With a baseline, the measured values that changed show their difference in parentheses. The
counts (`b&f`, `fp run`, `jumps`), the second table's `air s` and the whole third table are printed
without differences.

Here the rollout camera was raised from 85 to 120 units above the team (`rolloutUp` in
`plan_tuning.h`), and the suite ran on a directory with one short match. Only the 95th percentile
of the rig's speed moved, by 12 units per second:

```
match                              cuts/min       median s     short %      dead %       b&f    fp run jumps  kills shown %  same shots %   same air %     time
badlands                           9.1            6.9          0.0          5.0          0      4      1      83.3           -              -              0.70s
mean                               9.1            6.9          0.0          5.0                               83.3           -              -

rigs on air (limits 600 u/s, 120 deg/s; solid: inside solid or path blocked)
match                              air s      speed p95      turn p95       over limit s   world over s   solid s        hidden s       jumps      time
badlands                           22.8       443 (-12)      115            0.2            0.0            0.0            0.0            0          0.00s
mean                               22.8       443            115            0.2            0.0            0.0            0.0            sum 0

planned rigs' traces per director step (budget 60000; kept, shortened, deferred, stopped: work the budget left out)
match                              steps      traces       memo         max step     at budget    kept     shortened  deferred   stopped
badlands                           238        49471        39496        21138        0            0        0          0          0
```

In the `mean` rows, the jumps of the second table are a sum over all matches (`sum 0`), and the
counts of the first table are left out.

Replay your own folder of matches on four threads, keeping the outputs elsewhere:

```sh
tf2-director suite ~/matches -j 4 --out /tmp/suite-out
```

Check that the causal rigs still make the original SourcePawn director's decisions:

```sh
tf2-director suite --causal -b causal-baseline.json
```

On the recorded matches, `same shots %` and `same air %` must stay at 100.0 unless the causal code
was changed on purpose.

## The saved file

`--save` writes a JSON array with one object per match. `--baseline` reads it back. Its keys are
the columns of the tables: `match`, `seconds`, `error`, `cuts_per_minute`, `median_length`,
`short_percent`, `dead_percent`, `back_and_forth`, `first_person_run`, `rig_jumps`,
`kills_shown_percent`, `has_golden`, `identical_percent`, `air_agreement_percent`,
`rig_air_seconds`, `rig_metric_seconds`, `rig_speed_p95`, `rig_turn_p95`, `rig_over_seconds`,
`rig_world_over_seconds`, `rig_solid_seconds`, `rig_hidden_seconds` and `rig_air_jumps`. The third
table is not saved.

## Exit status

The suite exits with 0 when every match was replayed and measured. A match that fails gets its
error in its row, the other matches are still measured, and the suite exits with 1.

## See also

- [Workflows: tuning a rig](../workflows.md#tune-a-rig-and-check-for-regressions), the suite in a
  complete change.
- [Results](../results.md), the suite's numbers on the recorded matches.
