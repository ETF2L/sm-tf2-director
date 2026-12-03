# Natives reference

Every native, enum, enum struct and constant of `tf2director.inc`, the include of the `tf2director`
SourceMod extension. For how they fit together, read [the extension guide](extension.md) first.

Every native except `TF2Director_Reset` needs a director, made by `TF2Director_Reset`, and raises
a native error without one. Every tick a native stores or steps to must lie in 0 to 2^30, and every
float of a position, an angle or an enum struct must be finite; the **Errors** of each native below
list only what it checks beyond that. A native that raises an error changes and writes nothing.

## Contents

- [Constants](#constants)
- [Enums](#enums)
- [Enum structs](#enum-structs)
- [Map and settings](#map-and-settings): `Reset`, `SetSettings`, `SetBroadcastDelay`, `AddCamera`,
  `CameraCount`, `GetCamera`, `ClearControlPoints`, `AddControlPoint`, `ControlPointCount`,
  `FindCameraForPoint`
- [Facts and samples](#facts-and-samples): `AddFact`, `FactCount`, `FirstFactAtOrAfter`,
  `AddSample`, `AddObjective`, `GetObjectiveAt`, `PruneHistory`
- [Causal rigs](#causal-rigs): `SetRigSubject`, `StepRigs`, `GetRigPose`, `RigClearChoices`
- [The director step](#the-director-step): `Decide`, `StartShot`, `ForgetCurrentShot`,
  `FinishStep`, `GetCurrentShot`, `ShotBroadcasts`, `GetStepTimes`
- [Planned rigs](#planned-rigs): `GetPlannedShot`, `GetPlannedPose`
- [Timeline log](#timeline-log): `OpenLog`, `CloseLog`, `IsLogOpen`
- [Replay](#replay): `Replay`
- [Stocks](#stocks): `ShotKindName`

## Constants

| Constant | Value | Meaning |
|---|---|---|
| `NO_POINT` | -1 | No control point. |
| `NO_CAMERA` | -1 | No map camera. |
| `NO_RIG` | -1 | No rig. |
| `MAX_CONTROL_POINTS` | 8 | The most control points a map can have. |
| `RIG_WIDE` | 0 | The causal wide rig. |
| `RIG_POINT` | `MAXPLAYERS + 1` (102) | The causal point rig. Rigs 1 to `MAXPLAYERS` follow the client of the same index. |
| `RIG_COUNT` | `MAXPLAYERS + 2` (103) | The number of causal rigs. |
| `PLANNED_RIG_FIRST` | `RIG_COUNT` (103) | The first planned rig: follow, then wide, point, rollout, jump and push. |
| `PLANNED_RIG_TYPES` | 6 | The number of planned rigs. |
| `PLANNED_RIG_PAIRS` | 2 | Camera and look entity pairs per planned rig. |
| `RIG_VIEW_HEIGHT` | 72.0 | The height the SourceTV client adds to both chase targets. Place rig entities this much lower than their pose. |
| `SHOT_REASON_LENGTH` | 32 | The size of `Shot.reason`. |
| `MAX_SHOT_BROADCASTS` | 2 | The most director commands one shot needs. |

## Enums

### FactKind

What each argument of [`TF2Director_AddFact`](#tf2director_addfact) holds, for each kind, as the
etf2l-director plugin passes them:

| Value | `actor` | `affected` | `amount` | `point` | `team` |
|---|---|---|---|---|---|
| `FactKind_Kill` | the killer | the victim | the assister, or 0 | `NO_POINT` | the killer's |
| `FactKind_Damage` | the attacker | the victim | the damage | `NO_POINT` | the attacker's |
| `FactKind_UberDeploy` | the medic | the patient | 0 | `NO_POINT` | the medic's |
| `FactKind_MedicDeath` | the killer | the medic | the medic's charge in percent | `NO_POINT` | the medic's |
| `FactKind_CapStart` | 0 | 0 | the number of cappers | the point | the capping team |
| `FactKind_CapBlocked` | the blocker | 0 | 0 | the point | the blocker's |
| `FactKind_Captured` | 0 | 0 | 0 | the point | the capturing team |
| `FactKind_RoundStart` | 0 | 0 | 0 | `NO_POINT` | 0 |
| `FactKind_RoundActive` | 0 | 0 | 0 | `NO_POINT` | 0 |
| `FactKind_RoundWin` | 0 | 0 | 0 | `NO_POINT` | the winner |
| `FactKind_Jump` | the jumper | 0 | 0 | `NO_POINT` | the jumper's |

`detail` is the game's `customkill` value for `FactKind_Kill` (1 is a headshot, 2 a backstab), and
0 for every other kind.

### ShotKind

`ShotKind_FirstPerson`, `ShotKind_Chase`, `ShotKind_Fixed`, and `ShotKind_Rig` (a moving camera
rig).

### DirectorDecision

| Value | Meaning |
|---|---|
| `DirectorDecision_Keep` | The shot on air stays. |
| `DirectorDecision_Extend` | The same view is sent again and held longer. Spectators see no cut. |
| `DirectorDecision_Cut` | A different shot goes on air. |

### DirectorReplayResult

| Value | Meaning |
|---|---|
| `DirectorReplay_Done` | The replay ran and its output was written. |
| `DirectorReplay_CannotRead` | The timeline log cannot be read. |
| `DirectorReplay_CannotWrite` | The output cannot be written, or was not written whole. |
| `DirectorReplay_TooLong` | The log's ticks span more than a day. It was read but not replayed, and nothing was written. |

## Enum structs

Enum structs are passed to the natives as `any[]` together with their size, which the extension
checks. A plugin compiled against an include whose enum structs differ from the extension's gets a
native error instead of wrong data.

### PlayerSample

A player as read twice a second, stamped with the server tick.

| Field | Type | Meaning |
|---|---|---|
| `tick` | int | The server tick of the reading. |
| `origin` | float[3] | The player's position (`GetClientAbsOrigin`). |
| `health` | int | Current health. |
| `team` | int | Team number. |
| `class` | any | A `TFClassType`. Declared `any` so the include needs no `tf2.inc`. |
| `alive` | bool | Whether the player is alive. |
| `healers` | int | Medics healing the player (`m_nNumHealers`). |
| `uberCharge` | float | 0.0 to 1.0, medics only. |
| `angles` | float[2] | Eye pitch and yaw. |
| `onGround` | bool | Whether the player stands on the ground. |

### ObjectiveSample

The control points at one tick.

| Field | Type | Meaning |
|---|---|---|
| `tick` | int | The server tick of the reading. |
| `contestedPoint` | int | The point being fought over, or `NO_POINT`. |
| `frontlinePoint` | int | The point at the front line, or `NO_POINT`. |
| `roundActive` | bool | Whether the round is live. |
| `owners` | int[8] | Each point's owner team, 0 for none. |
| `cappingTeams` | int[8] | Each point's capping team, 0 for none. |

### MapCamera

An enabled `info_observer_point`.

| Field | Type | Meaning |
|---|---|---|
| `entity` | int | Its entity index. |
| `origin` | float[3] | Its position. |
| `angles` | float[3] | Its angles. |
| `fov` | float | Its field of view; 0 or less becomes 90. |
| `point` | int | The index of its associated control point, or `NO_POINT`. |
| `welcome` | bool | Whether it is the map's default welcome camera. |

### Shot

What spectators should see.

| Field | Type | Meaning |
|---|---|---|
| `kind` | ShotKind | The kind of shot. |
| `target` | int | The player shown, 0 for an untargeted fixed shot. |
| `target2` | int | A chase shot's second player, 0 for none. |
| `position` | float[3] | A fixed shot's camera position. |
| `angles` | float[3] | A fixed shot's pitch and yaw. |
| `fov` | float | A fixed shot's field of view. |
| `rig` | int | A rig shot's rig index. |
| `duration` | float | Seconds the shot should be held. |
| `reason` | char[32] | Why it was chosen, such as `kill` or `rollout`. |

### ShotOnAir

The bookkeeping of the shot on air.

| Field | Type | Meaning |
|---|---|---|
| `camera` | int | The map camera index, -2 for a computed camera, `NO_CAMERA` for player and rig shots. |
| `score` | float | The score the shot won with. |
| `eventTick` | int | The tick of the fact it frames, 0 for fillers. |
| `startTick`, `endTick` | int | The broadcast ticks it starts and is planned to end at. |

### Broadcast

One director command: an `hltv_chase` or an `hltv_fixed` event, with the fields SourceTV Manager's
forced shots take.

| Field | Type | Meaning |
|---|---|---|
| `isFixed` | bool | True for `hltv_fixed`, false for `hltv_chase`. |
| `target1` | int | Chase: the entity followed. |
| `target2` | int | Chase: the entity looked at, or 0. |
| `distance`, `phi`, `theta` | int | Chase: the camera's distance and angles around the target. |
| `inEye` | bool | Chase: first person. |
| `position`, `angles`, `fov` | float | Fixed: the camera. |
| `target` | int | Fixed: the entity it looks at, or 0. |

### DirectorReplay

What a replay read and did.

| Field | Type | Meaning |
|---|---|---|
| `firstTick`, `lastTick` | int | The ticks of the first and last line read. |
| `facts`, `samples`, `objectives` | int | The lines of each kind read. |
| `cuts` | int | The cuts the replay made. |
| `rigSamples` | int | How many times the rigs took a sample (each time, every running rig writes a line). |
| `map` | char[64] | The map the log was recorded on. |

## Map and settings

### TF2Director_Reset

```sourcepawn
native void TF2Director_Reset(const char[] map, float tickInterval);
```

Makes a new director for the map: no cameras or control points, the default settings (planned
rigs on), no broadcast delay, empty stores, nothing on air, the timeline log closed and no step
times. The calling plugin drives the director from now on.

| Parameter | Meaning |
|---|---|
| `map` | The map's name. |
| `tickInterval` | The server's tick interval in seconds (`GetTickInterval()`). |

**Errors:** a tick interval outside 0.001 to 0.1, or a map name with a quote, a backslash or a
control character.

### TF2Director_SetSettings

```sourcepawn
native void TF2Director_SetSettings(float leadTime, float minShot, float maxShot, bool mapCameras,
                                    float captureRadius, int capturePush, bool plannedRigs,
                                    float rigMaxFlight);
```

Sets the director's settings; every later decision takes them.

| Parameter | Default | Meaning |
|---|---|---|
| `leadTime` | 2.0 | Seconds a shot is cut before the event it frames. |
| `minShot` | 4.0 | The shortest shot in seconds, unless an event forces a cut. |
| `maxShot` | 10.0 | The longest shot in seconds before the director reconsiders. |
| `mapCameras` | true | Use the map's cameras for fixed shots; false computes every fixed camera. |
| `captureRadius` | 700.0 | Units around a control point within which players count for a capture shot. |
| `capturePush` | 4 | Attackers near the point that make an uncontested capture a forced shot. |
| `plannedRigs` | true | Rig shots go on the planned rigs, and the plugin places their poses; false keeps rig shots on the causal rigs. |
| `rigMaxFlight` | 4.0 | Seconds a planned camera may fly within its shot; a longer flight jumps instead. |

**Errors:** a lead time, shortest or longest shot outside 0 to 600 seconds, a shortest shot longer
than the longest, a capture radius outside 0 to 65536, a capture push outside 0 to `MAXPLAYERS`,
or a longest flight outside 0.1 to 600 seconds. The settings then stay as they were.

### TF2Director_SetBroadcastDelay

```sourcepawn
native void TF2Director_SetBroadcastDelay(float seconds);
```

Sets how far the server's present is ahead of the broadcast tick: `tv_delay`, minus any pre-roll
the plugin decides ahead by.

**Errors:** seconds outside 0 to 120.

### TF2Director_AddCamera

```sourcepawn
native void TF2Director_AddCamera(const any[] camera, int size = sizeof(MapCamera));
```

Adds one of the map's cameras (a `MapCamera`), in the map's order.

### TF2Director_CameraCount

```sourcepawn
native int TF2Director_CameraCount();
```

Returns the number of map cameras added.

### TF2Director_GetCamera

```sourcepawn
native bool TF2Director_GetCamera(int index, any[] camera, int size = sizeof(MapCamera));
```

Fills `camera` with the map camera at `index`. Returns false for an index out of range.

```sourcepawn
for (int index = 0; index < TF2Director_CameraCount(); index++) {
	MapCamera camera;
	TF2Director_GetCamera(index, camera);
	PrintToServer("camera %d: entity %d, point %d", index, camera.entity, camera.point);
}
```

### TF2Director_ClearControlPoints

```sourcepawn
native void TF2Director_ClearControlPoints();
```

Forgets the map's control points. The objective samples stay.

### TF2Director_AddControlPoint

```sourcepawn
native int TF2Director_AddControlPoint(const float position[3]);
```

Adds the map's next control point, by index from 0, and returns its index.

**Errors:** more than `MAX_CONTROL_POINTS` points.

### TF2Director_ControlPointCount

```sourcepawn
native int TF2Director_ControlPointCount();
```

Returns the number of control points added.

### TF2Director_FindCameraForPoint

```sourcepawn
native int TF2Director_FindCameraForPoint(int point);
```

Returns the index of the map camera that sees the players on the control point, or `NO_CAMERA`
if none does. Use it to check a map's cameras, for example in a status command:

```sourcepawn
for (int point = 0; point < TF2Director_ControlPointCount(); point++) {
	PrintToServer("point %d: camera %d", point, TF2Director_FindCameraForPoint(point));
}
```

**Errors:** a point the director does not have.

## Facts and samples

### TF2Director_AddFact

```sourcepawn
native void TF2Director_AddFact(int tick, FactKind kind, int actor, int affected, int amount, int point, int team,
                                int detail = 0);
```

Adds a fact and writes it into the timeline log when one is open. See [FactKind](#factkind) for
what the arguments mean for each kind.

Facts should come in tick order. One older than the newest is inserted after the facts of its
tick, while the log keeps the order of the calls. `actor`, `affected`, `amount`, `point`, `team`
and `detail` are taken as they are.

**Errors:** a kind that is not a `FactKind`.

### TF2Director_FactCount

```sourcepawn
native int TF2Director_FactCount();
```

Returns the number of facts stored.

### TF2Director_FirstFactAtOrAfter

```sourcepawn
native int TF2Director_FirstFactAtOrAfter(int tick);
```

Returns the index of the first stored fact at or after `tick`, or `TF2Director_FactCount()` if
there is none. Together with `TF2Director_FactCount` it tells how many facts lie ahead of a tick,
for example how many events the director already knows of beyond the broadcast tick:

```sourcepawn
int ahead = TF2Director_FactCount() - TF2Director_FirstFactAtOrAfter(broadcastTick);
```

### TF2Director_AddSample

```sourcepawn
native void TF2Director_AddSample(int client, const any[] sample, int size = sizeof(PlayerSample));
```

Adds a `PlayerSample` of `client` and writes it into the timeline log when one is open. Samples
should come in tick order per client; an older one is inserted after the client's samples of its
tick.

**Errors:** a client outside 1 to `MAXPLAYERS`.

### TF2Director_AddObjective

```sourcepawn
native void TF2Director_AddObjective(const any[] sample, int size = sizeof(ObjectiveSample));
```

Adds an `ObjectiveSample` and writes it into the timeline log when one is open. Samples should
come in tick order; an older one is inserted after the samples of its tick.

**Errors:** a contested or frontline point other than `NO_POINT` or 0 to 7, or an owner or capping
team other than 0 to 3.

### TF2Director_GetObjectiveAt

```sourcepawn
native bool TF2Director_GetObjectiveAt(int tick, any[] sample, int size = sizeof(ObjectiveSample));
```

Fills `sample` with the newest objective sample at or before `tick`. Returns false if there is
none.

```sourcepawn
ObjectiveSample objective;
if (TF2Director_GetObjectiveAt(broadcastTick, objective)) {
	PrintToServer("contested point %d, round active %d", objective.contestedPoint, objective.roundActive);
}
```

### TF2Director_PruneHistory

```sourcepawn
native void TF2Director_PruneHistory(int broadcastTick);
```

Drops the facts and samples more than 10 seconds behind the broadcast tick, which no decision
looks at any more. Call it once per director step.

## Causal rigs

### TF2Director_SetRigSubject

```sourcepawn
native void TF2Director_SetRigSubject(int client, bool alive, bool onGround, const float eye[3],
                                      const float angles[2]);
```

Gives a player on RED or BLU to the follow rigs for the next `TF2Director_StepRigs`. Clients
without a subject since the last step count as absent.

| Parameter | Meaning |
|---|---|
| `client` | The player. |
| `alive`, `onGround` | The player's state. |
| `eye` | The eye position (`GetClientEyePosition`). |
| `angles` | Eye pitch and yaw. |

**Errors:** a client outside 1 to `MAXPLAYERS`.

### TF2Director_StepRigs

```sourcepawn
native bool TF2Director_StepRigs(int tick, float dt);
```

Steps every causal rig to `tick`, `dt` seconds after the previous step, with the subjects set since
the last step. When a rig sample is due (twice a second), the rigs take one and write it into the
timeline log when one is open. Returns true when they sampled.

**Errors:** a `dt` that is negative.

### TF2Director_GetRigPose

```sourcepawn
native bool TF2Director_GetRigPose(int rig, float origin[3], float look[3], bool &jumped);
```

Where a causal rig's camera (`origin`) and look entity (`look`) belong after the last
`TF2Director_StepRigs`. `jumped` tells whether the rig jumped since its last sample; teleport its
entities only then. Returns false while the rig does not run.

**Errors:** a rig outside 0 to `RIG_COUNT - 1`.

### TF2Director_RigClearChoices

```sourcepawn
native int TF2Director_RigClearChoices(const float look[3], float distance, int &firstClear);
```

A debugging aid: returns how many wide rig spots around `look` at `distance` can see it, scored
with the players the wide rig framed last. `firstClear` receives the first clear spot, or -1. The
etf2l-director plugin's `rigdebug` command uses it to check why the wide rig finds no spot around a
point:

```sourcepawn
float look[3] = {0.0, 0.0, 300.0};
int firstClear;
int clear = TF2Director_RigClearChoices(look, 800.0, firstClear);
PrintToServer("%d clear spots at 800 units, first %d", clear, firstClear);
```

**Errors:** a distance that is negative.

## The director step

### TF2Director_Decide

```sourcepawn
native DirectorDecision TF2Director_Decide(int broadcastTick, any[] shot, int size = sizeof(Shot));
```

Decides for the broadcast tick. Unless the decision is `DirectorDecision_Keep`, `shot` receives the
shot to broadcast, which then waits: `TF2Director_StartShot` puts it on air, or
`TF2Director_ForgetCurrentShot` drops it when it cannot be broadcast. Every step ends with
`TF2Director_FinishStep`. With planned rigs, the poses that went on air before the tick are written
into the timeline log as rig lines.

### TF2Director_StartShot

```sourcepawn
native void TF2Director_StartShot(int serverTick);
```

Puts the shot of the last decision on air and writes its line into the timeline log when one is
open. `serverTick` is the tick the line records, usually `GetGameTickCount()`.

**Errors:** no decided shot waits.

### TF2Director_ForgetCurrentShot

```sourcepawn
native void TF2Director_ForgetCurrentShot();
```

Forgets the shot on air and any decided shot that waits. Use it when a shot cannot be broadcast,
for example a rig shot whose rig has no entities.

### TF2Director_FinishStep

```sourcepawn
native void TF2Director_FinishStep(int broadcastTick);
```

Ends the director step of the broadcast tick, after `TF2Director_Decide` and
`TF2Director_StartShot`. With planned rigs, the rest of the planned shot on air is planned anew, at
most 10 seconds ahead.

### TF2Director_GetCurrentShot

```sourcepawn
native bool TF2Director_GetCurrentShot(any[] shot, any[] onAir, int shotSize = sizeof(Shot),
                                       int onAirSize = sizeof(ShotOnAir));
```

Fills `shot` with the shot on air and `onAir` with its `ShotOnAir` bookkeeping. Returns false while
there is none.

```sourcepawn
Shot shot;
ShotOnAir onAir;
if (TF2Director_GetCurrentShot(shot, onAir)) {
	char kind[16];
	ShotKindName(shot.kind, kind, sizeof(kind));
	PrintToServer("on air: %s on %d (%s), broadcast ticks %d-%d", kind, shot.target, shot.reason,
	              onAir.startTick, onAir.endTick);
}
```

### TF2Director_ShotBroadcasts

```sourcepawn
native int TF2Director_ShotBroadcasts(const any[] shot, bool afterFixedShot, int modeResetTarget, int rigCamera,
                                      int rigLook, any[] first, any[] second, int shotSize = sizeof(Shot),
                                      int broadcastSize = sizeof(Broadcast));
```

Turns a shot into its director commands, in their order, and returns how many of `first` and
`second` it filled. Returns 0 when the shot cannot be broadcast: a rig shot without its entities.

| Parameter | Meaning |
|---|---|
| `shot` | The shot. |
| `afterFixedShot` | Whether the shot on air before is a fixed shot. |
| `modeResetTarget` | Any entity a chase shot may target, used when `afterFixedShot` is true. |
| `rigCamera`, `rigLook` | A rig shot's camera and look entity, -1 for other shots. |
| `first`, `second` | Receive the `Broadcast`s. |

A fixed shot after a fixed shot gets a chase shot on `modeResetTarget` first. The TF2 client takes
a fixed shot's angles and field of view only when it switches into fixed mode, and never renders
the chase in between.

**Errors:** a kind that is not a `ShotKind`, or a duration that is negative.

### TF2Director_GetStepTimes

```sourcepawn
native int TF2Director_GetStepTimes(float &median, float &p99, float &max);
```

What the current map's director steps cost on the game thread, in milliseconds: `Decide`,
`StartShot` and `FinishStep` of each step together. Returns the number of steps since
`TF2Director_Reset`; without any, the three values are left unchanged.

## Planned rigs

### TF2Director_GetPlannedShot

```sourcepawn
native bool TF2Director_GetPlannedShot(int &rig, int &pair, int &sceneStartTick);
```

The planned shot on air, after `TF2Director_StartShot` put it there. Returns false while no planned
shot is on air.

| Parameter | Meaning |
|---|---|
| `rig` | Its planned rig, `PLANNED_RIG_FIRST` to `PLANNED_RIG_FIRST + PLANNED_RIG_TYPES - 1`. |
| `pair` | The rig's entity pair that shows it, 0 or 1. A new scene of a rig type takes the pair the previous one did not. |
| `sceneStartTick` | The broadcast tick its scene went on air at. |

### TF2Director_GetPlannedPose

```sourcepawn
native bool TF2Director_GetPlannedPose(int tick, float origin[3], float look[3]);
```

Where the planned shot's camera and look point are at `tick`, as a frame shows them: between two
planned poses on the line from one to the next (unless the later one jumped), the first pose
before the plan, the last pose after it. Valid until the next `TF2Director_FinishStep`.

Returns false without a planned shot on air, or for a tick before the last pose that went on air.

## Timeline log

### TF2Director_OpenLog

```sourcepawn
native bool TF2Director_OpenLog(const char[] demoFilename, int tick, float delay, float tickInterval,
                                const char[] map);
```

Opens the timeline log next to the demo and writes its `recording` line. The log's path is the
demo's path without `.dem`, with `.timeline.jsonl`, relative to the game folder. A log already open
is closed first, without telling whether it was written whole. Returns false if the log cannot be
opened.

| Parameter | Meaning |
|---|---|
| `demoFilename` | The demo being recorded. |
| `tick` | The current server tick. |
| `delay` | `tv_delay` in seconds. |
| `tickInterval` | The server's tick interval. |
| `map` | The map's name. |

**Errors:** a delay outside 0 to 120, a tick interval outside 0.001 to 0.1, or a demo or map name
with a quote, a backslash or a control character.

### TF2Director_CloseLog

```sourcepawn
native bool TF2Director_CloseLog();
```

Closes the timeline log, if one is open. Returns false when the log opened last was not written
whole (a full disk): lines or its end are missing. Returns true when it was, or when no log was
opened since `TF2Director_Reset`.

### TF2Director_IsLogOpen

```sourcepawn
native bool TF2Director_IsLogOpen();
```

Returns whether a timeline log is open, for example to show it in a status command.

## Replay

### TF2Director_Replay

```sourcepawn
native DirectorReplayResult TF2Director_Replay(const char[] timeline, const char[] output, int serverTick, any[] run,
                                               int size = sizeof(DirectorReplay));
```

Replays a timeline log with a director of its own, on the current map's cameras and control points
and the live director's settings: it reads the log, steps the rigs over its samples, runs the
policy at the director's cadence, and writes the rig and shot lines into `output`. The live
director is not touched.

| Parameter | Meaning |
|---|---|
| `timeline` | The timeline log, relative to the game folder. |
| `output` | The output to write, relative to the game folder. |
| `serverTick` | The tick the shot lines record. |
| `run` | Receives a `DirectorReplay` with what the replay read and did. |

The replay runs at once on the server's main thread, so the server stands still until it is done.
A 20 minute match takes one to two seconds with the tool's BSP traces; the engine's traces may be
slower. Replay only while nobody plays or watches.

The log's values are checked as described in
[what a reader accepts](timeline-log.md#what-a-reader-accepts). The log's tick interval is used,
unless it is the six digit truncation of the live director's own (`0.014999` for 0.015), which
keeps the live value. A log spanning more than a day is not replayed (`DirectorReplay_TooLong`),
and `run` then holds what was read. An output that could not be written whole gives
`DirectorReplay_CannotWrite` after the replay, with `run` complete.

## Stocks

### ShotKindName

```sourcepawn
stock void ShotKindName(ShotKind kind, char[] buffer, int maxlen);
```

Writes a shot kind's name as the timeline log writes it: `first_person`, `chase`, `fixed` or `rig`.

## See also

- [The extension guide](extension.md), how the natives fit together.
- [Broadcasting shots and moving rigs](extension-broadcasting.md), sending shots and the rig entities.
