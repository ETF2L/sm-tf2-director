# Using the C++ library

The director is a C++17 library without SourceMod or engine headers. The `tf2-director` tool and the
`tf2director` extension are both built on it, and you can build your own programs on it too: a
replay service, a batch analysis of a league's demos, or a director for another way of feeding
SourceTV.

This page shows how to link the library and how its main types fit together. The headers in
`core/include/director/` and `bsp/include/director/bsp/` document every type and function.

## Contents

- [The two libraries](#the-two-libraries)
- [Linking with CMake](#linking-with-cmake)
- [Replaying a timeline log](#replaying-a-timeline-log)
- [Driving a director live](#driving-a-director-live)
- [Providing your own world](#providing-your-own-world)
- [Main types](#main-types)
- [Floating point](#floating-point)

## The two libraries

| CMake target | Headers | What it is |
|---|---|---|
| `director` | `core/include/director/` | The director: settings, stores, cut policy, causal and planned rigs, the timeline log, replays. Depends only on yyjson, which is included. |
| `director_bsp` | `bsp/include/director/bsp/` | A world read from a map's BSP file, with its brushes, displacements and static props, and the map's cameras and control points from its entity lump. Depends on `director`. |

The director never traces on its own: everything that needs the map's geometry takes a
`director::World` as a parameter. `director_bsp` gives you one for any map file; the extension
gives the engine's.

## Linking with CMake

Add this repository as a subdirectory, excluded from `all` so only what you link is built:

```cmake
cmake_minimum_required(VERSION 3.20)
project(replay_match LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)

add_subdirectory(path/to/sm-tf2-director sm-tf2-director EXCLUDE_FROM_ALL)

add_executable(replay_match replay_match.cpp)
target_link_libraries(replay_match PRIVATE director_bsp)
```

Link `director` alone if you bring your own world.

## Replaying a timeline log

The shortest useful program loads a map, replays a timeline log on it and writes the cut. It does
what `tf2-director replay` does:

```cpp
// Replays a timeline log on a map's BSP and prints how many cuts it made.
#include <cstdio>

#include "director/bsp/map.h"
#include "director/director.h"
#include "director/replay.h"

int main(int argc, char **argv) {
	if (argc != 4) {
		std::fprintf(stderr, "usage: %s MAP.bsp TIMELINE OUTPUT\n", argv[0]);
		return 2;
	}

	director::bsp::Result<director::bsp::Map> map = director::bsp::Map::Load(argv[1]);
	if (!map) {
		std::fprintf(stderr, "%s: %s\n", argv[1], map.error.c_str());
		return 1;
	}

	director::Settings settings;  // the defaults: planned rigs on
	director::Director director(map.value->Info(), settings);

	director::ReplayRun run;
	director::ReplayResult result =
	    director::RunReplay(director, argv[2], argv[3], 0, map.value->GetWorld(), run);
	if (result != director::ReplayResult::Done) {
		std::fprintf(stderr, "replay failed (%d)\n", static_cast<int>(result));
		return 1;
	}
	std::printf("%s: ticks %d to %d, %d cuts, %d rig samples\n", run.info.map.c_str(), run.info.firstTick,
	            run.info.lastTick, run.cuts, run.rigSamples);
	return 0;
}
```

```
$ ./replay_match /srv/tf2/tf/maps/cp_badlands.bsp match.timeline.jsonl cut.jsonl
cp_badlands: ticks 8868 to 12901, 9 cuts, 113 rig samples
```

`bsp::Map::Load` reads the static props' models from the map's own files, then from the `tf/`
directory above the map's folder and the `hl2/` next to it. To read them from another
installation, or to leave the props out, pass `LoadOptions`. To find a map by name the way the
tool does, use `bsp::FindMapFile`. `GetPropStats` tells how many props had no model:

```cpp
std::vector<std::string> directories = {"/srv/tf2/tf/maps", "/home/me/maps"};
director::bsp::Result<std::string> path = director::bsp::FindMapFile("cp_badlands", directories);
if (!path) {
	std::fprintf(stderr, "%s\n", path.error.c_str());
	return 1;
}

director::bsp::LoadOptions options;
options.gameDirectory = "/srv/tf2/tf";  // where the props' models are
options.staticProps = true;             // false: traces ignore static props
director::bsp::Result<director::bsp::Map> map = director::bsp::Map::Load(*path.value, options);
if (map && map.value->GetPropStats().missingModel > 0) {
	std::fprintf(stderr, "%d solid props have no model and are left out\n", map.value->GetPropStats().missingModel);
}
```

## Driving a director live

On a live server, the director is fed as the match happens and decides four times a second. The
example below feeds two players and one kill by hand and runs the director step over 20 seconds, on
a world without walls:

```cpp
// Feeds a director by hand and runs its live step, on a world without walls.
#include <cstdio>

#include "director/director.h"
#include "director/world.h"

int main() {
	director::MapInfo map;
	map.name = "example";

	director::Settings settings;
	settings.plannedRigs = false;  // player and causal rig shots only
	director::Director director(map, settings);
	director.SetTickInterval(0.015f);
	director.SetBroadcastDelay(10.0f);

	director::OpenWorld world;  // every trace runs free

	// Two players, sampled every half second (33 ticks) for 30 seconds.
	for (int tick = 0; tick <= 2000; tick += 33) {
		for (int client = 1; client <= 2; client++) {
			director::PlayerSample sample;
			sample.tick = tick;
			sample.origin = {client * 200.0f, 0.0f, 0.0f};
			sample.health = 200;
			sample.team = client == 1 ? director::kTeamRed : director::kTeamBlue;
			sample.playerClass = director::kClassSoldier;
			sample.alive = !(client == 1 && tick >= 1000);
			sample.onGround = true;
			director.GetSnapshots().Add(client, sample);
		}
	}

	// Client 2 kills client 1 at tick 1000.
	director::Fact kill;
	kill.Set(1000, director::FactKind::Kill, 2, 1, 0, director::kNoPoint, director::kTeamBlue);
	director.GetTimeline().Add(kill);

	// The director step, four times a second (every 17 ticks at 0.015 s).
	for (int broadcastTick = 17; broadcastTick <= 1300; broadcastTick += 17) {
		director::ShotDecision decided = director.Decide(broadcastTick, world);
		if (decided.decision != director::Decision::Keep) {
			bool extend = decided.decision == director::Decision::Extend;
			director.StartShot(decided.shot, decided.candidate, broadcastTick, extend);
			if (!extend) {
				std::printf("tick %d: %s on %d (%s)\n", broadcastTick,
				            director::ShotKindName(decided.shot.kind), decided.shot.target,
				            decided.shot.reason.c_str());
			}
		}
		director.FinishStep(broadcastTick, world);
	}
	return 0;
}
```

```
tick 17: first_person on 1 (idle)
tick 901: first_person on 2 (kill)
```

With a 10 second delay the director knows of the kill long before spectators see it, and cuts to
the killer 1.5 seconds ahead of it. In a real program the samples and facts arrive as the match
runs, and the samples are fed before each step reads them.

The live step always has three parts:

1. `Director::Decide` decides for the broadcast tick. Nothing goes on air yet.
2. Unless the decision is `Keep`, `Director::StartShot` puts the shot on air once it has been
   broadcast. If it cannot be broadcast, call `Director::ForgetCurrentShot` instead.
3. `Director::FinishStep` ends the step. With planned rigs, it plans the rest of the shot on air.

Causal rigs are stepped separately, every server tick: `Director::StepRigsLive` with the players'
eye positions (`RigSubjects`), then `Director::SampleRigs`. Planned rig poses for any tick come
from `Director::GetPlannedRigs().FramePoseAt`. The extension's `LiveDirector`
(`extension/src/live_director.cpp`) is a complete example of all of this.

For a replay, `Director::DirectAt` is one whole step (`Decide`, `StartShot` and `FinishStep`), and
`Director::DirectReplay` runs every step from one tick to another.

## Providing your own world

A world answers three questions about the map. Implement `director::World` to trace through
anything else, for example a physics engine or a game's own trace function:

```cpp
class MyWorld : public director::World {
public:
	director::Trace TraceRay(director::Vec3 start, director::Vec3 end, director::Mask mask) const override;
	director::Trace TraceHull(director::Vec3 start, director::Vec3 end, director::Vec3 mins, director::Vec3 maxs,
	                          director::Mask mask) const override;
	bool PointOutsideWorld(director::Vec3 point) const override;
};
```

| Function | Answers |
|---|---|
| `TraceRay` | Where a ray from `start` to `end` stops. |
| `TraceHull` | Where a box from `mins` to `maxs` around its center, swept from `start` to `end`, stops. |
| `PointOutsideWorld` | Whether a point lies outside the map's sealed space. |

The `Mask` says what stops a trace:

- `Mask::SolidBrushOnly` meets the world alone: solid brushes, displacements and static props.
  These never move while a map runs, so their answers may be remembered for the whole map.
- `Mask::Visible` also meets entities that block the view, such as doors and moving brushes. Its
  answer can change at any moment, and the planned rigs remember it only within one director step.

A world must keep to this rule. `director::IsStaticTrace` tells which traces count as static.
`director::OpenWorld` is a world without geometry, where every trace runs free; it is useful for
tests of anything that does not depend on walls.

## Main types

| Type | Header | Purpose |
|---|---|---|
| `Director` | `director.h` | The director: map, settings, stores, rigs, the shot on air, and the step functions. |
| `Settings` | `director.h` | The settings, with the plugin's defaults. |
| `MapInfo`, `MapCamera`, `ControlPoint` | `map.h` | What the director knows of the map. |
| `Timeline`, `Fact`, `FactKind` | `timeline.h` | The facts. |
| `Snapshots`, `PlayerSample` | `snapshots.h` | The player samples. |
| `Objective`, `ObjectiveSample` | `objective.h` | The objective samples and the control points. |
| `Shot`, `ShotKind` | `shots.h` | A shot. |
| `ShotDecision`, `Decision` | `director.h`, `candidates.h` | What a step decided. |
| `Rigs`, `RigSample`, `RigJump` | `rigs.h` | The causal rigs' state and samples. |
| `PlannedRigs`, `PlanTuning` | `planned_rigs.h`, `plan_tuning.h` | The planned rigs and every value they are tuned with. |
| `TimelineLogWriter`, `ReplayInfo` | `timeline_log.h` | Writing and reading timeline logs. |
| `RunReplay`, `ReplayResult` | `replay.h` | A whole replay in one call. |
| `World`, `OpenWorld`, `Trace`, `Mask` | `world.h` | The traces the director asks for. |
| `bsp::Map`, `bsp::LoadOptions`, `bsp::FindMapFile` | `bsp/map.h` | A map loaded from its BSP file. |

Functions that take values from outside check them and throw `std::invalid_argument` or
`std::logic_error` on a value they cannot work with; the headers say which.

## Floating point

The library repeats the SourcePawn director's arithmetic exactly, which depends on how floats are
rounded. Its own build compiles with `-ffp-contract=off` (no fused multiply-add) and SSE math; the
extension's 32-bit build adds `-msse2 -mfpmath=sse`. These flags apply to the library's own targets
through `add_subdirectory`. Your own code may use any flags, but a library compiled with other ones
may make slightly different decisions than the extension does.

## See also

- [How the director works](how-it-works.md), the ideas behind the types.
- [The timeline log](timeline-log.md), the format `RunReplay` reads and writes.
- [Contributing](../CONTRIBUTING.md), building and testing the library.
