# tf2-director view

Writes one HTML page that shows a cut on a top-down map.

Numbers say that something is wrong, but not why. `view` draws the match as it happened: where the
players were, which shot was on air, where each camera stood and where it looked. It is the
quickest way to understand a single bad shot.

## Usage

```
tf2-director view TIMELINE REPLAY [--compare REPLAY2] [--map PATH.bsp] [--speed 600] [--turn 120]
                                  [--game DIR] [--no-props] [-o OUT.html]
```

| Option | Default | Meaning |
|---|---|---|
| `TIMELINE` | | The timeline log of the match. |
| `REPLAY` | | A replay output of that timeline. |
| `--compare REPLAY2` | | A second replay output of the same timeline, shown as a second track. |
| `--map PATH.bsp` | | Draw the map underneath and trace the rig metrics through it. |
| `--speed U` | 600 | The rig speed limit in units per second. |
| `--turn D` | 120 | The rig turn limit in degrees per second. |
| `--game DIR` | `DIRECTOR_GAME`, else the build's default | The game directory the static props' models are read from. |
| `--no-props` | | Draw and trace the map without its static props. |
| `-o PATH`, `--output PATH` | `REPLAY`'s file name plus `.html`, in the current directory | The page to write. |

Unlike the other commands, `view` does not look for the map on its own: tracing the height map
takes a moment, and a page without it is often enough to follow the players and shots. Without
`--map` the page has no map underneath and the rig metrics are untraced.

## The page

The page is a single self-contained HTML file that needs no network, so it can be mailed or
attached to an issue. It shows:

- the players as dots in their team colors;
- the shot on air at the slider's broadcast tick, with its target highlighted;
- the rig cameras with their look point and path. The planned rigs are named: planned follow,
  planned wide, planned point, rollout, jump and push;
- the map cameras with their field of view;
- the facts, on a timeline and briefly on the map;
- a shot list that seeks to a shot when you click it;
- the [metrics](metrics.md) and [rig metrics](rigs.md) of the cut.

The path of the rig on air is drawn over the 5 seconds around the slider. A segment is red where the
camera is over the speed limit and orange where it is over the turn limit. Squares mark samples
inside solid or behind a blocked path; rings mark samples where the subject is hidden. The side
panel shows the current segment's speed and turn rate.

With `--map`, the backdrop is a height map of the world, traced straight down every 16 units (every
32 units on large maps).

## Controls

| Input | Action |
|---|---|
| Drag | Pan |
| Mouse wheel | Zoom |
| Double click | Fit the map to the window |
| Space | Play and pause |
| Left and right arrow | Seek 5 seconds |
| Shift with left and right arrow | Seek 30 seconds |

## Examples

Look at a replay on its map:

```sh
tf2-director view match.timeline.jsonl match.timeline.jsonl.lab.jsonl --map /srv/tf2/tf/maps/cp_badlands.bsp -o cut.html
```

```
wrote cut.html (545176 bytes) in 0.6s
```

Show the planned and the causal cut of a match together, to see where they disagree:

```sh
tf2-director replay match.timeline.jsonl --causal -o causal.jsonl
tf2-director view match.timeline.jsonl match.timeline.jsonl.lab.jsonl --compare causal.jsonl \
    --map /srv/tf2/tf/maps/cp_badlands.bsp -o planned-vs-causal.html
```

The second replay appears as a second shot track with the disagreements marked, and its cameras in
another color.

## See also

- [compare](compare.md) for the same comparison in numbers.
- [bake](bake.md) to watch the cut in the TF2 client.
