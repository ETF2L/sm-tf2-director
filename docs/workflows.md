# Workflows

This page walks through the tasks the project is used for, from start to finish. Each section is
self-contained. The commands assume `tf2-director` is on your `PATH` and that `DIRECTOR_GAME` points
at a TF2 installation's `tf/` folder (see
[maps and the game directory](tool/README.md#maps-and-the-game-directory)).

## Contents

- [From a recorded match to a directed demo](#from-a-recorded-match-to-a-directed-demo)
- [Find out why the director chose a shot](#find-out-why-the-director-chose-a-shot)
- [Tune a rig and check for regressions](#tune-a-rig-and-check-for-regressions)
- [Check a game server's cut against the library](#check-a-game-servers-cut-against-the-library)

## From a recorded match to a directed demo

**The situation:** a league match was played and recorded as a SourceTV demo,
`1531289-cp_process_f12.dem`, on a server without the director. You want to watch it the way a
directed broadcast would have shown it.

**1. Write the timeline log.** The demo holds every game event and every player's position, but
not in the form the director reads. `timeline` extracts it:

```sh
tf2-director timeline 1531289-cp_process_f12.dem
```

This writes `1531289-cp_process_f12.timeline.jsonl` next to the demo and prints a summary of the
map, the facts and the players it found.

**2. Replay it.** The replay runs the director over the whole match, on the map's BSP file:

```sh
tf2-director replay 1531289-cp_process_f12.timeline.jsonl
```

The cut is in `1531289-cp_process_f12.timeline.jsonl.lab.jsonl`. A 20 minute match takes one to
two seconds.

**3. Check the cut's numbers.** Before watching, see whether anything looks off:

```sh
tf2-director metrics 1531289-cp_process_f12.timeline.jsonl.lab.jsonl 1531289-cp_process_f12.timeline.jsonl
```

Around 10 cuts per minute, a median shot of 4 to 7 seconds, a few percent of air time on dead
players and two thirds of the kills shown are typical. See [results](results.md) for the means
over eight recorded matches.

**4. Bake the demo.** `bake` replays the timeline again and writes a demo with the cut and the
camera rigs in it:

```sh
tf2-director bake 1531289-cp_process_f12.dem -o director-process.dem
```

**5. Watch it.** Copy `director-process.dem` into the TF2 client's `tf/` folder, start the game and
run in its console:

```
playdemo director-process
spec_autodirector 1
```

## Find out why the director chose a shot

**The situation:** while watching a baked demo you notice a cut to a player who did nothing
interesting, at about 7 minutes 30 seconds into the match. The match's files are `match.dem`,
`match.timeline.jsonl` and its replay `match.timeline.jsonl.lab.jsonl`, played on cp_process_f12.

**1. Find the shot.** Every shot line records the broadcast tick, the reason, the score and the
fact it frames. A demo's ticks are the server's ticks, counted from the server's start, so the log
does not begin at tick 0. First read the tick it starts at from its `recording` line:

```sh
jq 'select(.type == "recording") | .tick' match.timeline.jsonl
```

```
8867
```

At 0.015 seconds a tick (66.7 ticks a second), 7:30 is 30000 ticks later, at about tick 38900. List
the shots within 15 seconds of it:

```sh
jq -r 'select(.type == "shot" and .broadcast_tick > 37900 and .broadcast_tick < 39900)
       | "\(.broadcast_tick) \(.kind) target \(.target) \(.reason) score \(.score) event \(.event_tick)"' \
    match.timeline.jsonl.lab.jsonl
```

A reason of `action`, `hold` or `idle` means a filler: no event was due, and the player scored
highest for what they would do next. `event 0` confirms no fact was framed.

**2. Look at it on the map.** Draw the cut and drag the slider to that time, or click the shot in
the shot list:

```sh
tf2-director view match.timeline.jsonl match.timeline.jsonl.lab.jsonl --map "$DIRECTOR_GAME/maps/cp_process_f12.bsp" -o cut.html
```

The page shows where every player was, which facts were coming, and what the camera saw.

**3. Compare with the other rig family.** If the shot is a rig shot, check whether the causal
director made the same choice:

```sh
tf2-director replay match.timeline.jsonl --causal -o causal.jsonl
tf2-director compare causal.jsonl match.timeline.jsonl.lab.jsonl --timeline match.timeline.jsonl
```

The first divergences list each side's shot at every broadcast tick where the two cuts part.

## Tune a rig and check for regressions

**The situation:** the planned wide rig feels too slow on large maps, and you want to try a higher
speed limit without making anything else worse. This needs a build of the library from source; see
[CONTRIBUTING.md](../CONTRIBUTING.md). The examples use a folder `~/matches` with the timeline logs
of the recorded matches you test on, and their maps installed.

**1. Save a baseline** before changing anything, and keep its replays in `before-out/`:

```sh
cmake --build build && ./build/director-tests
./build/tf2-director suite ~/matches --save before.json --out before-out
./build/tf2-director suite ~/matches --causal --save causal-before.json --out causal-out
```

The second run is for the parity check in step 6.

**2. Make the change.** Every tuning value of the planned rigs is in
`core/include/director/plan_tuning.h`. The wide rig's limits are its `wideLimits`:

```cpp
// speed (was 510), turn, acceleration, turn acceleration, relative to the player
PlanLimits wideLimits{560.0f, 102.0f, 1275.0f, 408.0f, false};
```

**3. Rebuild, test and run the suite against the baseline:**

```sh
cmake --build build && ./build/director-tests
./build/tf2-director suite ~/matches -b before.json
```

Most numbers that changed show their difference in parentheses; the counts and the third table do
not, so compare those with the baseline run by eye. Look at the second table in
particular: `world over s` must stay at 0.0, and `solid s` and `hidden s` should not grow. In the
third table, `at budget`, `kept`, `shortened`, `deferred` and `stopped` must stay at 0.

**4. Look at a match that changed.** Pick a match whose numbers moved and view the new cut, which
the suite wrote to `suite-out/`, against the old one in `before-out/`:

```sh
./build/tf2-director view ~/matches/gullywash.timeline.jsonl suite-out/gullywash.timeline.jsonl.lab.jsonl \
    --compare before-out/gullywash.timeline.jsonl.lab.jsonl --map "$DIRECTOR_GAME/maps/cp_gullywash_final1.bsp"
```

**5. Watch it.** If you have the match's demo, bake it and watch the stretches that changed in the
client:

```sh
./build/tf2-director bake gullywash.dem -o wide-faster.dem --timeline ~/matches/gullywash.timeline.jsonl
```

**6. Check parity.** A change to the planned rigs must not touch the causal rigs. Against the
causal baseline from step 1, no number may change:

```sh
./build/tf2-director suite ~/matches --causal -b causal-before.json --out causal-after
```

**7. Accept or revert.** If the change is an improvement, save the new run as the baseline for
the next change:

```sh
./build/tf2-director suite ~/matches --save before.json --out before-out
```

If it is not, undo the edit and rebuild:

```sh
git checkout core/include/director/plan_tuning.h
cmake --build build
```

## Check a game server's cut against the library

**The situation:** the director runs on a test server through the etf2l-director plugin and the
`tf2director` extension. You want to confirm the server decides exactly what the library decides
offline.

**1. Record a match on the server.** With the plugin running, every SourceTV recording gets a
timeline log next to it, for example `demos/match.dem` and `demos/match.timeline.jsonl`.

**2. Replay it on the server.** As a root admin, in the server console:

```
sm_etf2l_director replay demos/match.timeline.jsonl
```

The server replays the log through the extension and writes
`demos/match.timeline.jsonl.replay.jsonl`. The server stands still while it replays, so do this
when nobody is playing.

**3. Replay it with the tool.** Copy both files to your machine and replay the same log:

```sh
tf2-director replay match.timeline.jsonl -o match.lab.jsonl
```

**4. Compare.**

```sh
tf2-director compare match.timeline.jsonl.replay.jsonl match.lab.jsonl --timeline match.timeline.jsonl
```

With the causal rigs, both sides agree on every shot. With the planned rigs, expect 99.9 percent
identical shots: the planned rigs make many traces, and the engine's traces and the BSP world's
part on a few of them. Shot lines also differ in their `tick` field, which the server fills with its
own tick and the tool with 0.
