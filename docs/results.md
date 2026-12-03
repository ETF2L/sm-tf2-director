# Results

How the library compares with the SourcePawn director it replaced, what the planned rigs changed,
and what a director step costs. All numbers were measured on eight recorded 6v6 matches from
demos.tf, each replayed on its own map, unless a section says otherwise.

## Contents

- [Parity with the SourcePawn director](#parity-with-the-sourcepawn-director)
- [Causal and planned rigs](#causal-and-planned-rigs)
- [The cut](#the-cut)
- [Game server against desktop](#game-server-against-desktop)
- [Cost of a director step](#cost-of-a-director-step)

## Parity with the SourcePawn director

Before the library was allowed to decide differently, it had to decide exactly like the SourcePawn
director it replaced. The reference is that director's own replays of the eight matches on a real
server, the **golden replays**, which are identical from run to run.

With the causal rigs (planned rigs off), the library repeats them:

| | Library against the SourcePawn director |
|---|---|
| Shot lines | 100.0% identical |
| Air time showing the same kind and target | 100.0% |
| Rig lines | Nearly all identical. The rest are follow rig poses a few units apart, from the engine's physics tolerances on static props. |
| Air time with the same kind and target, when the BSP world leaves out static props (the SourcePawn director's traces hit them) | 97.5% |

The extension's replay on a game server gives the same lines as the plugin's, byte for byte, apart
from the server tick the shot lines are stamped with.

One change was made on purpose: the policy and the rigs read the control points' state from the
recorded objective samples at the live tick, not from the live objective resource, which the
SourcePawn director read even in a replay. It made no difference on the eight matches.

## Causal and planned rigs

The means over the eight matches, from the suite's second table. The planned rigs are measured with
their tuning of 2026-11-30, which was reviewed in a TF2 client playing baked demos and run under the
etf2l-director plugin on its test server.

| | Causal | Planned |
|---|---|---|
| Rig shots on air | 567 s | 634 s |
| Speed, 95th percentile | 663 u/s | 645 u/s |
| Turn rate, 95th percentile | 105 deg/s | 115 deg/s |
| Over the limits (600 u/s, 120 deg/s) | 53.1 s | 38.7 s |
| World rigs over the limits | 11.1 s | 0.0 s |
| Inside solid or path blocked | 21.0 s | 1.6 s |
| Subject hidden | 0.0 s | 8.3 s |
| Rig jumps on air, all eight matches together | 0 | 5 |

The causal rigs show no hidden time because the causal director leaves a rig shot before its rig
loses sight of its subject. Why the planned rigs' subject is hidden more often is explained under
[known weaknesses](planned-rigs.md#known-weaknesses).

All the time the planned rigs spend over the limits is the planned follow rig riding with fast
players, whose limits hold relative to the player. The turn rate's 95th percentile of 115 deg/s is
the 120 deg/s limit times the planner's margin of 0.96.

The planned rigs also found 92 pushes in 37 rounds (2.5 per round, 1.7 to 3.0 per match), and put
106 push shots on air.

## The cut

The cut itself changes little with planned rigs. Short shots rose with the push shots, which
outrank kills and can cut into a shot that just started:

| | Causal | Planned |
|---|---|---|
| Cuts per minute | 10.1 | 10.8 |
| Median shot | 5.0 s | 4.6 s |
| Short shots (under 2 s) | 0.7% | 3.9% |
| On dead players | 2.3% | 2.3% |
| Kills shown | 66.6% | 66.9% |

## Game server against desktop

The etf2l-director plugin's replays of the eight matches on its test server with the planned rigs
(engine traces) against the library's on a desktop (BSP traces): 99.9% of the shots are identical
and 99.7% of the air time shows the same. The rest is where the two worlds' traces part, which
matters only for the planned rigs' many traces. The causal rigs, which trace far less, agree at
100.0%.

## Cost of a director step

**On a desktop**, with BSP traces including static props, on finely sampled timelines of four
matches. Each step's time is the least of five runs; traces are those sent to the world, not
answered from the memo.

| Match | Causal, max | Planned, median | Planned, p99 | Planned, max | Traces, p99 | Traces, max |
|---|---|---|---|---|---|---|
| cp_sunshine | 1.3 ms | 0.05 ms | 5.5 ms | 12.8 ms | 2046 | 6998 |
| cp_process_f12 | 0.05 ms | 0.04 ms | 3.4 ms | 5.9 ms | 1889 | 5313 |
| koth_product | 0.02 ms | 0.05 ms | 4.8 ms | 10.1 ms | 1956 | 7323 |
| cp_gullywash | 1.2 ms | 0.04 ms | 2.9 ms | 21.0 ms | 2029 | 18885 |

The heaviest steps are route searches into space not traced before. No step of the recorded
matches comes near the trace budget of 60000; the most is 36601, on cp_snakewater's finely sampled
timeline.

**On a game server**, the test server's bot match (cp_badlands, 12 bots, a 10 second delay), on the
game thread, with `Decide`, `StartShot` and `FinishStep` together: median 0.01 ms, 99th percentile
4 to 8 ms, and at most 8 to 104 ms over a map. The longest steps are the planned wide rig's
replanning. Judged from these measurements, the trace budget allows a step roughly 100 ms of engine
traces.

**A whole replay** of a 20 minute match takes one to two seconds on a desktop; the eight matches of
the suite take about 3 seconds in parallel with the causal rigs and 6 to 8 seconds with the planned
rigs.

## See also

- [The planned rigs](planned-rigs.md), what the numbers measure and the known weaknesses.
- [suite](tool/suite.md), the command that produces most of these numbers.
