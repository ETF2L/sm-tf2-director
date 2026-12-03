# The `tf2-director` command line tool

`tf2-director` runs the director on your desktop, without a game server. It turns SourceTV demos
into timeline logs, replays them through the director, measures and compares the resulting cuts,
draws them on a map, and writes demos that a TF2 client plays with the cut in them.

Use it to try a change to the director on many recorded matches in seconds, to find out why the
director chose a shot, or to produce a directed demo of a match that was recorded without one.

## Contents

- [Getting the tool](#getting-the-tool)
- [Commands](#commands)
- [A first run](#a-first-run)
- [Options](#options)
- [Maps and the game directory](#maps-and-the-game-directory)
- [Environment variables](#environment-variables)
- [Exit status and errors](#exit-status-and-errors)

## Getting the tool

The tool is a single binary. Each release on GitHub has an archive for each platform, where
`<tag>` is the release tag such as `v1.0.0`, with the binary and its licenses:

| Platform | Archive |
|---|---|
| Linux x86_64 | `sm-tf2-director-tool-<tag>-linux-x86_64.tar.gz` |
| Windows x86_64 | `sm-tf2-director-tool-<tag>-windows-x86_64.zip` |
| macOS arm64 (Apple Silicon, macOS 11 or newer) | `sm-tf2-director-tool-<tag>-macos-arm64.tar.gz` |

The macOS binary is not signed, so macOS blocks it after the download. Allow it once in System
Settings under Privacy & Security, or remove the quarantine flag:

```sh
xattr -d com.apple.quarantine tf2-director
```

The director's float math follows the SourcePawn plugin on Linux x86_64 only. On Windows and macOS,
the platform's own sine, cosine and arc tangent, and on Apple Silicon a plain square root in place
of the SSE estimate, can round differently, so a replay there may differ slightly from one on Linux
or on a game server.

To build it yourself, see [building the tool](../../CONTRIBUTING.md#building-the-library-and-the-tool).

The tool reads maps and models from a TF2 installation, so you need TF2 (the client or a dedicated
server) on the same machine. See [maps and the game directory](#maps-and-the-game-directory).

## Commands

| Command | What it does | Page |
|---|---|---|
| `timeline` | Writes the timeline log of a SourceTV demo. | [timeline](timeline.md) |
| `replay` | Replays a timeline log through the director and writes the cut. | [replay](replay.md) |
| `suite` | Replays a whole directory of matches in parallel and measures every cut. | [suite](suite.md) |
| `metrics` | Measures what irritates viewers in a cut. | [metrics](metrics.md) |
| `rigs` | Measures how the camera rigs of a cut move. | [rigs](rigs.md) |
| `compare` | Compares two cuts of the same match. | [compare](compare.md) |
| `view` | Writes an HTML page that shows a cut on a map. | [view](view.md) |
| `bake` | Writes a demo with the cut in it, for a TF2 client. | [bake](bake.md) |
| `help` | Lists the commands, or describes one. | |

`tf2-director help` lists the commands. `tf2-director help COMMAND`, `tf2-director COMMAND --help`
and `tf2-director COMMAND -h` print a command's usage.

## A first run

The three commands below take a recorded match to a demo with a directed cut in it. The
[workflows](../workflows.md) page walks through this and other tasks in detail.

```sh
tf2-director timeline match.dem                           # writes match.timeline.jsonl
tf2-director replay match.timeline.jsonl                  # writes match.timeline.jsonl.lab.jsonl
tf2-director bake match.dem -o director-match.dem         # replays again and writes the demo
```

## Options

Options and positional arguments may come in any order after the command name:

- A long option takes its value as the next word or after `=`: `--map cp_badlands.bsp` and
  `--map=cp_badlands.bsp` are the same.
- A short option takes its value as the next word: `-o out.jsonl`.
- A flag takes no value: `--causal`. Writing `--causal=1` is an error.
- An unknown option is an error.

Several options mean the same in every command that has them:

| Option | Meaning |
|---|---|
| `--map PATH.bsp` | The map's BSP file. Without it, most commands find the map by the name in the timeline log; see below. |
| `--game DIR` | The `tf/` directory of the TF2 installation whose models the map's static props use. |
| `--no-props` | Leave the map's static props out of every trace. |
| `--causal` | Use the causal rigs instead of the planned rigs, like the original SourcePawn director. |
| `--speed U` | The rig speed limit to measure against, in units per second. Default 600. |
| `--turn D` | The rig turn limit to measure against, in degrees per second. Default 120. |
| `--json` | Print the numbers as JSON instead of a table. |
| `-o PATH`, `--output PATH` | The file to write. |
| `-q`, `--quiet` | Print no summary. |

## Maps and the game directory

Every command that traces (`replay`, `suite`, `rigs` and `bake`, and `compare` and `view` when they
have a map) needs the map's BSP file and the models of its static props. The tool looks for them in
a TF2 installation's game directory, the `tf/` folder that contains `maps/`.

The game directory is the first of:

1. the `--game DIR` option,
2. the `DIRECTOR_GAME` environment variable,
3. the default the tool was built with (`DIRECTOR_GAME_DEFAULT`, see
   [building](../../CONTRIBUTING.md#building-the-library-and-the-tool)). The released tool has none,
   so set `DIRECTOR_GAME` or pass `--game`.

Without a game directory, a map given with `--map` reads its props' models from the directory above
the map's directory (`tf/` for `tf/maps/cp_badlands.bsp`), and finding a map by name fails:

```
tf2-director: match.timeline.jsonl: no directory to find cp_badlands.bsp in; give --game or --map, or set DIRECTOR_GAME or DIRECTOR_MAPS
```

The map is:

1. the `--map PATH.bsp` option, when given;
2. otherwise a file named after the timeline log's map (`cp_badlands.bsp` for
   `"map":"cp_badlands"`), searched in the directories of `DIRECTOR_MAPS`, separated by colons
   (semicolons on Windows). When `DIRECTOR_MAPS` is not set, the game directory's `maps/` is
   searched instead; it is not searched in addition.

Two commands differ: `view` uses a map only when `--map` is given, and `compare` looks for one only
when `--timeline` is given. Both run without traces otherwise.

The map name comes from the demo, so the tool refuses a name that could point outside the map
directories: an empty name, a name containing `/`, `\` or a NUL byte, and `.` or `..`.

Static prop models are read from the map's own embedded files first, then from the game directory,
then from the `hl2/` directory next to it. A solid prop whose model is found nowhere is left out
of every trace, and the command prints a warning with the number of such props:

```
warning: /srv/tf2/tf/maps/cp_example.bsp: the models of 12 solid static props are neither in the map nor in the game directory /srv/tf2/tf (or hl2 next to it), so traces miss them; give --game or set DIRECTOR_GAME
```

A typical setup for a dedicated server installed in `/srv/tf2` and a folder of community maps:

```sh
export DIRECTOR_GAME=/srv/tf2/tf
export DIRECTOR_MAPS=/srv/tf2/tf/maps:$HOME/maps
tf2-director replay match.timeline.jsonl
```

## Environment variables

| Variable | Used by | Meaning |
|---|---|---|
| `DIRECTOR_GAME` | every command that traces | The game directory, unless `--game` is given. |
| `DIRECTOR_MAPS` | every command that traces | Directories to find maps in, separated by colons (semicolons on Windows), instead of the game directory's `maps/`. |
| `DIRECTOR_SUITE` | `suite` | The directory of matches to replay, unless one is given on the command line. |

## Exit status and errors

Every command exits with 0 on success and 1 on an error. Errors go to standard error, prefixed with
`tf2-director:`:

```
$ tf2-director replay match.timeline.jsonl --causal=1
tf2-director: option --causal takes no value
```

`suite` also exits with 1 when any one match could not be replayed or measured, after printing the
results of all the others.

## See also

- [Workflows](../workflows.md), complete tasks with the tool.
- [The timeline log](../timeline-log.md), the format every command reads or writes.
- [Documentation overview](../../README.md#documentation).
