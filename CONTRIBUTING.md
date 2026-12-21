# Contributing

This page is for people who build, test and change sm-tf2-director. For what the project does and
how to use it, start with the [README](README.md).

## Contents

- [Repository layout](#repository-layout)
- [Building the library and the tool](#building-the-library-and-the-tool)
- [Running the unit tests](#running-the-unit-tests)
- [The natives' tests](#the-natives-tests)
- [The regression suite](#the-regression-suite)
- [Changing the director](#changing-the-director)
- [Code style](#code-style)
- [Continuous integration and releases](#continuous-integration-and-releases)
- [Licensing](#licensing)

## Repository layout

| Directory | Contents |
|---|---|
| `core/` | The director library (`director` target): settings, stores, cut policy, causal and planned rigs, the timeline log, replays. |
| `bsp/` | The BSP world (`director_bsp` target): maps, static props and traces without a game server. |
| `lab/` | The `tf2-director` command line tool. |
| `extension/` | The `tf2director` SourceMod extension, its include and its SourcePawn tests. |
| `tests/` | The unit tests of the library, the BSP world, the tool and the extension's `LiveDirector`. |
| `vendor/` | yyjson. |
| `docs/` | The documentation. |
| `licenses/` | The GPL texts referenced by `LICENSE.txt`. |

## Building the library and the tool

You need CMake 3.20 or newer, Ninja and a C++17 compiler (GCC or Clang) on Linux x86_64.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

This builds the libraries, the tool `build/tf2-director` and the unit tests `build/director-tests`.
libtfdemo, which the tool reads demos with, is downloaded from its GitHub release on the first
configure, checked against the SHA-256 in `CMakeLists.txt` and built along. The tarball stays in
`build/vendor/`, so later configures work offline.

Cache variables set where the tool and the tests look for files by default:

| Variable | Default | Used for |
|---|---|---|
| `DIRECTOR_GAME_DEFAULT` | empty | The game directory when neither `--game` nor `DIRECTOR_GAME` names one. Empty means none, as in the released tool. |
| `DIRECTOR_DEMOS_DIRECTORY` | `../../etf2l/etf2l-director/server/demos`, relative to this repository | The tests' recorded matches: `demostf/` and `e2e-director.dem`. |
| `DIRECTOR_GOLDEN_PLANNED_DIRECTORY` | `DIRECTOR_DEMOS_DIRECTORY/golden-planned` | The matches `tf2-director suite` replays by default. |
| `DIRECTOR_GOLDEN_DIRECTORY` | `DIRECTOR_DEMOS_DIRECTORY/golden` | The matches `tf2-director suite --causal` replays by default, and the tests' golden timelines. |

Set them once when configuring, for example to your TF2 client:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DDIRECTOR_GAME_DEFAULT="$HOME/.steam/steam/steamapps/common/Team Fortress 2/tf"
```

## Running the unit tests

```sh
./build/director-tests
```

It ends with a summary, for example:

```
9761 checks in 168 tests (11 skipped), 0 failed
```

Each test prints its name as it runs. To run only some, pass part of their name:

```sh
./build/director-tests Planned
```

Tests that need a map or a recorded match **skip** when the file is missing, and say which. They
expect:

- the recorded matches of the etf2l-director plugin in `DIRECTOR_DEMOS_DIRECTORY` and
  `DIRECTOR_GOLDEN_DIRECTORY` (see the cache variables above);
- maps and the game files found like the tool finds them: through `DIRECTOR_MAPS`, `DIRECTOR_GAME`
  or `DIRECTOR_GAME_DEFAULT`.

Outside that workspace most of these tests skip, which is expected. CI runs the tests with only
`cp_badlands.bsp` available. To run the map tests locally, point `DIRECTOR_MAPS` at a folder with
the maps:

```sh
DIRECTOR_MAPS=$HOME/maps ./build/director-tests
```

To add a test, put a `TEST(Name)` function into a `.cpp` file in `tests/`; CMake picks up new files.
`CHECK` records a failure and goes on, `REQUIRE` stops the test, and `SKIP("why")` marks it skipped
when a file it needs is missing:

```cpp
#include "test.h"

TEST(TwoAndTwoMakeFour) {
	CHECK(2 + 2 == 4);
}
```

## The natives' tests

The extension loads through Metamod:Source to get the engine's trace interface, and `smrunner`
loads no Metamod:Source plugins. AMBuild therefore also builds a **natives' test build**,
`tf2director-natives-test`: the same SourceMod layer, loaded as a plain SourceMod extension, with
every trace running free. It is used only by the tests and never shipped. AMBuild builds it on
Linux only, where `smrunner` runs; the Windows build (MSVC) has no natives' tests.

The tests in `extension/tests/` run on both architectures:

| Test | Checks |
|---|---|
| `test_boundary.sp` | Native errors for wrong arguments and calls before a reset, the enum structs' sizes, and that the director goes with its driving plugin (details below). |
| `test_map_and_stores.sp`, `test_director.sp` | Every native with good arguments, every enum struct field by field, and a native error for each native's values out of range. |
| `tf2director_skewed.sp` | A helper plugin that declares the natives with other signatures. |
| `tf2director_driver.sp` | A helper plugin that drives the director from another plugin, with the extension required and no tf2 extension. |
| `test_optional.sp` | Loads `tf2director_optional.sp`, which includes the include with the extension optional, without the extension. |

`test_boundary.sp` checks that these raise a native error:

- an argument count other than the native's declaration;
- an array or string outside the plugin's memory, or an array running past its end;
- an enum struct of another size;
- every native except `TF2Director_Reset` before the first reset.

It also checks every enum struct's size, and unloads the driving plugin to see the director go.

`extension/tests/include/tf2director_tests.inc` holds the tests' shared helpers. The extension's
behaviour with the real engine is tested end to end by the etf2l-director plugin, not here.

## The regression suite

The suite replays recorded matches and measures every cut; see [suite](docs/tool/suite.md). Its
default matches are eight 6v6 matches from demos.tf, kept with the etf2l-director plugin:

- `golden/` holds their timeline logs with the SourcePawn director's own replays next to them.
- `golden-planned/` holds the same logs with the plugin's replays with the planned rigs.

Neither the matches nor the baselines are part of this repository, and the default directories
exist only in the maintainers' workspace. Elsewhere, give the suite a directory of your own
timeline logs, or set `DIRECTOR_SUITE`. Save your baselines with `--save` and keep them outside
version control.

## Changing the director

Every change to the library is measured before it is accepted:

1. Run the unit tests.
2. Run the suite against a saved baseline and look at every number that changed.
3. Look at the matches that changed with `view`, and watch them with `bake`.

[Workflows: tune a rig](docs/workflows.md#tune-a-rig-and-check-for-regressions) shows a complete
change. Keep these in mind:

- **The causal rigs and the policy without planned rigs must keep parity** with the SourcePawn
  director: `suite --causal` gives 100.0% identical shots and air time on the golden matches. Change
  that code only on purpose.
- **Do not tune against trace differences.** The BSP world traces like the engine for the
  director's traces. What is left between the two (a few units on follow rigs, 0.1% of shots with
  planned rigs) comes from the engine's physics tolerances and is not a bug to tune away.
- **Keep the float rules.** The library repeats the SourcePawn director's arithmetic. Every
  translation unit is compiled with `-ffp-contract=off` and SSE math (`-msse2 -mfpmath=sse` on
  32-bit x86). Fused multiply-add or x87 math gives other floats and other decisions.
- **Keep the extension, its include and its tests in step.** A change to a native's arguments or
  an enum struct changes `extension/src/natives.cpp`, `extension/src/cells.cpp`,
  `extension/scripting/include/tf2director.inc` and the tests together. The extension checks enum
  struct sizes and argument counts, so a plugin built against an older include gets an error
  instead of wrong data.
- **Keep the timeline log format.** The library writes it byte for byte like the SourcePawn plugin
  did; see [the timeline log](docs/timeline-log.md).
- **Update the documentation** in the same change.

## Code style

- C++: follow the style of the surrounding code, indented with tabs.
- SourcePawn: `pawncritic` and `pawntidy` from
  [sourcepawn-tools](https://github.com/davenonymous/sourcepawn-tools) check `extension/scripting/`
  and `extension/tests/` in CI. Run the same checks locally before committing:

  ```sh
  pawncritic extension/scripting extension/tests
  pawntidy --check extension/scripting extension/tests
  pawntidy --write extension/scripting extension/tests   # to apply the formatting
  ```
- Comments explain what the code does and why, not how it came to be.

## Continuous integration and releases

The workflow `.github/workflows/ci.yml` runs on every push, pull request and manual run:

| Job | Does |
|---|---|
| Lint | Checks the SourcePawn files with pawncritic and pawntidy. |
| Build (linux) | Builds the extension for x86 and x86_64 against pinned SourceMod, Metamod:Source and hl2sdk commits, checks its exports and that it needs at most glibc 2.35, runs the natives' tests, and packs `sm-tf2-director-<tag>-linux.tar.gz`. |
| Build (windows) | Builds the extension for x86 and x86_64 with MSVC and its static runtime against the same commits, and checks its exports and that it needs no C++ runtime library. |
| Pack (windows) | Packs `sm-tf2-director-<tag>-windows.zip`: the Linux archive with the Windows libraries in place of the Linux ones. |
| Unit | Builds the library, the tool and the unit tests with Clang, runs the tests with `cp_badlands.bsp`, checks the tool's glibc version, and packs `sm-tf2-director-tool-<tag>-linux-x86_64.tar.gz`. |
| Tool | Builds only the tool for Windows (x86_64, MSVC, static runtime) and macOS (arm64, macOS 11 or newer), and packs `sm-tf2-director-tool-<tag>-windows-x86_64.zip` and `sm-tf2-director-tool-<tag>-macos-arm64.tar.gz`. |
| Release | For a pushed `v*` tag: checks that the tag matches `SMEXT_CONF_VERSION` in `extension/src/smsdk_config.h`, then publishes all archives as a GitHub release. |

To release version 1.2.3, set `SMEXT_CONF_VERSION` to `"1.2.3"`, commit, and push the tag
`v1.2.3`.

## Licensing

sm-tf2-director is licensed under the GNU General Public License version 3 with the SourceMod
exceptions; see [LICENSE.txt](LICENSE.txt). Contributions are accepted under the same terms.
