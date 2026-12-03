# tf2-director bake

Writes a copy of a SourceTV demo with the director's cut in it.

Numbers and top-down pages only go so far: whether a cut works is decided by watching it. `bake`
writes the cut into the demo itself, so a normal TF2 client plays the match with the director's
shots and moving camera rigs, exactly as a spectator of a live server would have seen them.

## Usage

```
tf2-director bake DEMO -o OUT.dem [--causal] [--timeline TIMELINE | --replay REPLAY.jsonl]
                       [--map MAP.bsp] [--game DIR] [--no-props] [--seconds S] [--no-check] [-q]
```

| Option | Default | Meaning |
|---|---|---|
| `DEMO` | | The SourceTV demo to bake the cut into. |
| `-o OUT.dem`, `--output OUT.dem` | | The demo to write. Required, and must not be `DEMO` itself. |
| `--timeline TIMELINE` | `DEMO` with `.timeline.jsonl` in place of `.dem` | The timeline log to replay. |
| `--replay REPLAY.jsonl` | | Bake an existing replay output instead of replaying. |
| `--causal` | | Replay with the causal rigs. |
| `--map`, `--game`, `--no-props` | | As for [replay](replay.md). |
| `--seconds S` | the whole demo | Bake only the first S seconds of shots and rig moves. Above 0. |
| `--no-check` | | Do not read the result back and check it. Saves time on long demos once you trust the output. |
| `-q`, `--quiet` | | Print no summary. |

## Watching the result

Put the baked demo into the TF2 client's `tf/` folder and run in the client's console:

```
playdemo director-match
spec_autodirector 1
```

`spec_autodirector 1` makes the client follow the director events in the demo. Without it, the
client ignores the cut and shows its own spectator camera.

## What it writes

`bake` replays the timeline, or takes the given replay output, and writes the demo again with two
additions:

- **The rig entities.** Every rig that a shot uses (and, with planned rigs, every planned rig that
  has poses) gets a camera entity and a look entity, as the plugin spawns them:
  - invisible `CDynamicProp` entities with the model `models/items/ammopack_small.mdl`;
  - at entity indices above every entity of the demo, present from the first frame to the last;
  - moved every packet frame to the rig's pose at that frame's tick, so the client glides them
    between poses. A rig jump is marked so the client does not glide across it.
- **The cut.** Every shot becomes the `hltv_chase` or `hltv_fixed` events the plugin sends, in a
  frame of their own after the demo's frames of the shot's broadcast tick. A rig shot is a chase
  on the rig's camera entity, with its look entity as the second target.

Everything else is copied byte for byte. That includes director events already in the demo, for
example from a server that ran a director while recording; a client playing the baked demo follows
those as well as the new ones.

Unless `--no-check` is given, the written demo is parsed back and compared with the original frame
by frame: every original entity change and game event must be unchanged, the rig entities must be at
their poses and the cut's events at their ticks.

## Examples

Bake a demo whose timeline log lies next to it:

```sh
tf2-director bake match.dem -o director-match.dem
```

```
baked 14 shots (14 director events in 14 frames) and 2 rigs into director-match.dem (3335042 bytes, 1309 frames changed, 2620 rig entity entries)
  rig 103: camera entity 614, look entity 615, 132 poses
  rig 106: camera entity 616, look entity 617, 256 poses
checked: 3980 frames as the original's, 15832 rig entity places (largest error 0.043 units), 14 director events at their ticks
0.89s
```

The last line is the time the bake took.

Bake the causal director's cut instead, for a side by side viewing:

```sh
tf2-director bake match.dem -o causal-match.dem --causal
```

Bake a replay output you already have, for example one made on a game server:

```sh
tf2-director bake match.dem -o server-cut.dem --replay match.timeline.jsonl.replay.jsonl
```

Bake only the first two minutes, for a quick look at a rig change:

```sh
tf2-director bake match.dem -o first-minutes.dem --seconds 120
```

## See also

- [Workflows: from a recorded match to a directed
  demo](../workflows.md#from-a-recorded-match-to-a-directed-demo).
- [view](view.md) to inspect a cut without starting the game.
