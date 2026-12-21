# sm-tf2-director

An automatic camera director for Team Fortress 2's SourceTV. It decides what spectators see, cut by
cut, and flies moving cameras through the map, using the fact that SourceTV spectators watch the
match `tv_delay` seconds late: the director already knows what is about to happen.

The project has three parts, built on one C++ library:

- **A SourceMod extension**, `tf2director`, that runs the director on a game server (Linux or
  Windows).
- **A command line tool**, `tf2-director`, that runs the same director on a desktop: it replays
  recorded matches, measures and draws their cuts, and writes demos with the cut in them.
- **The director library** itself, a C++17 library without SourceMod or engine headers.

## Why

Watching a TF2 match through SourceTV's built-in director is tiring: it cuts late, misses kills,
lingers on dead players and jumps between unrelated views. A human camera operator does better,
but needs to be there for every match.

This director knows the future. With a 10 second delay it can cut to a player two seconds before
they score a kill, show the medic's uber as it pops, and move its cameras ahead of the action
instead of chasing it. Because the decisions live in a library, every change can be replayed on
many recorded matches in seconds, measured, and watched in a demo before it reaches a live server.

## Features

- **Cuts that follow the action.** Kills, ubers, medic deaths, captures and team pushes are shown
  as they happen, with rules against irritating cuts: no lingering on dead players, no hopping back
  and forth, no one second shots.
- **Moving camera rigs.** Follow cameras over a player's shoulder, wide shots of the fight, views
  of the contested point, rollouts out of spawn, blast jumps from the side and team pushes, planned
  from the known future to fly smooth paths around walls.
- **Replays on your desktop (Linux, Windows, macOS).** Any SourceTV demo can be turned into a
  timeline log and replayed without a game server; a 20 minute match takes one to two seconds.
- **Measurements.** Cuts per minute, shot lengths, time on dead players, kills shown, camera speed,
  turn rate, time inside walls and time with the subject hidden, for one match or a whole suite
  against a saved baseline.
- **Pictures and demos.** A self-contained HTML page shows a cut on a top-down map; a baked demo
  shows it in the TF2 client.
- **Parity.** With planned rigs off, the library makes exactly the decisions of the SourcePawn
  director it replaced, shot for shot.

## Quick start

**Direct a recorded match on your desktop.** Get the tool from a release (see
[getting the tool](docs/tool/README.md#getting-the-tool)) and point it at a TF2 installation:

```sh
export DIRECTOR_GAME="/path/to/Team Fortress 2/tf"
tf2-director timeline match.dem                     # what happened: match.timeline.jsonl
tf2-director replay match.timeline.jsonl            # the director's cut: match.timeline.jsonl.lab.jsonl
tf2-director bake match.dem -o director-match.dem   # a demo with the cut in it
```

In PowerShell on Windows, set the game directory with
`$env:DIRECTOR_GAME = "C:\Program Files (x86)\Steam\steamapps\common\Team Fortress 2\tf"` and run
`tf2-director.exe`. On macOS, Steam installs TF2 in
`~/Library/Application Support/Steam/steamapps/common/Team Fortress 2/tf`.

Then play `director-match.dem` in TF2 with `spec_autodirector 1`. See
[the command line tool](docs/tool/README.md).

**Drive the director from a SourceMod plugin.** [Install the extension](docs/extension.md#installing)
on the server. A plugin
creates a director for each map, feeds it the game's events and players, and four times a second
asks it what to show:

```sourcepawn
#include <tf2director>

public void OnMapStart() {
	char map[64];
	GetCurrentMap(map, sizeof(map));
	TF2Director_Reset(map, GetTickInterval());
}

// Four times a second, for the tick spectators are seeing:
void DirectorStep(int broadcastTick) {
	Shot shot;
	DirectorDecision decision = TF2Director_Decide(broadcastTick, shot);
	if (decision != DirectorDecision_Keep) {
		TF2Director_StartShot(GetGameTickCount());  // a cut or an extend goes on air
		if (decision == DirectorDecision_Cut) {
			PrintToServer("cut to %d (%s)", shot.target, shot.reason);
		}
	}
	TF2Director_FinishStep(broadcastTick);
}
```

[The extension guide](docs/extension.md) shows the complete plugin, including feeding the
director and [broadcasting its shots](docs/extension-broadcasting.md).

## Documentation

| Page | Read it to |
|---|---|
| [How the director works](docs/how-it-works.md) | Understand the broadcast tick, shots, rigs and replays. Start here. |
| [Workflows](docs/workflows.md) | Follow complete tasks: direct a recorded match, investigate a shot, tune a rig, check a server. |
| [The command line tool](docs/tool/README.md) | Use `tf2-director`, with one page per command. |
| [The extension guide](docs/extension.md) | Write a SourceMod plugin that drives the director. |
| [Broadcasting shots and moving rigs](docs/extension-broadcasting.md) | Send the director's shots to spectators and move its camera rigs. |
| [Natives reference](docs/natives.md) | Look up a native, enum struct or constant of `tf2director.inc`. |
| [The timeline log](docs/timeline-log.md) | Read or write the log format all parts share. |
| [The planned rigs](docs/planned-rigs.md) | Understand and tune the planned camera rigs. |
| [Using the C++ library](docs/library.md) | Build your own program on the director library. |
| [Results](docs/results.md) | See parity, rig quality and cost, measured on recorded matches. |
| [Contributing](CONTRIBUTING.md) | Build, test and change the project. |

## Related projects

- [etf2l-director](https://github.com/ETF2L/plugins/tree/master/etf2l-director), the SourceMod
  plugin that uses the extension on ETF2L's servers. Its documentation describes the director's
  settings and commands from a server operator's point of view.
- tf-demo-parser-cpp (libtfdemo), a C++ port of the Rust tf-demo-parser, which the tool reads and
  writes demos with.

## License

GNU General Public License version 3, with the exceptions SourceMod grants, as described in
[LICENSE.txt](LICENSE.txt). The tool and the extension include yyjson (MIT); the tool also includes
libtfdemo (MIT) and brush collision derived from Quake 2 (GPL version 2 or later, without the
exceptions).
