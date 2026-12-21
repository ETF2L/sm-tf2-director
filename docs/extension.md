# The tf2director SourceMod extension

The `tf2director` extension puts the director on a TF2 game server. A SourceMod plugin feeds it the
game's events and players, and it answers with the shots to broadcast and the poses of the camera
rigs. The [etf2l-director](https://github.com/ETF2L/plugins/tree/master/etf2l-director) plugin is
its main user; this page is for anyone who writes or maintains such a plugin.

The full list of natives, enum structs and constants is in the [natives reference](natives.md).

## Contents

- [Why an extension](#why-an-extension)
- [Requirements](#requirements)
- [Installing](#installing)
- [Including the extension in a plugin](#including-the-extension-in-a-plugin)
- [One director per server](#one-director-per-server)
- [The life of a map](#the-life-of-a-map)
- [A complete example plugin](#a-complete-example-plugin)
- [The timeline log](#the-timeline-log)
- [Replaying a log on the server](#replaying-a-log-on-the-server)
- [Errors](#errors)
- [Performance](#performance)
- [See also](#see-also)

## Why an extension

The director is a C++ library, which makes it testable and fast enough to replay a whole match in a
second or two on a desktop. The extension is the thin layer
that gives the same library to a game server: it answers the library's traces with the engine's
own, and it exposes the library to plugins as natives.

What needs the engine or SourceMod stays in the plugin: reading game events and players, spawning
and moving the rig entities, sending director commands to SourceTV, and recording demos.

## Requirements

- A TF2 dedicated server on Linux or Windows, 32-bit or 64-bit.
- SourceMod 1.12 and Metamod:Source. The extension loads through Metamod:Source, because it needs
  the engine's trace interface, and does not load without it.

The extension needs nothing else. A plugin that broadcasts the director's shots also needs:

- [SourceTV Manager](https://github.com/peace-maker/sourcetvmanager), for the broadcast tick,
  `tv_delay`, sending shots and the recording callbacks;
- [stvcameras](https://github.com/ETF2L/sm-stv-cameras), for planned rigs on a live server. It
  moves entities inside the frames SourceTV holds back for `tv_delay`, before spectators receive
  them. Without it, call `TF2Director_SetSettings` with `plannedRigs` false.

## Installing

Each release on GitHub has an archive per system, where `<tag>` is the release tag such as
`v1.0.0`:

| Archive | For |
|---|---|
| `sm-tf2-director-<tag>-linux.tar.gz` | Linux servers |
| `sm-tf2-director-<tag>-windows.zip` | Windows servers |

Both are laid out like a game folder; the Windows archive has `.dll` files in place of the `.so`
files:

```
addons/sourcemod/extensions/tf2director.ext.2.tf2.so       the 32-bit extension
addons/sourcemod/extensions/x64/tf2director.ext.2.tf2.so   the 64-bit extension
addons/sourcemod/scripting/include/tf2director.inc         the include for plugins
addons/sourcemod/licenses/...                              licenses
```

Unpack it into the server's `tf/` folder, on Linux for example:

```sh
tar -xzf sm-tf2-director-v1.0.0-linux.tar.gz -C /srv/tf2/tf
```

On Windows, extract the zip into the `tf` folder.

The director's float math follows the SourcePawn plugin on Linux. On Windows, the runtime's own
sine, cosine and arc tangent can round differently, so a Windows server's decisions may differ
slightly from a Linux server's on the same match.

The extension loads when a plugin that requires it loads. To check, run `sm exts list` in the
server console; it is listed as `TF2 Director`.

## Including the extension in a plugin

```sourcepawn
#include <tf2director>
```

By default a plugin that includes `tf2director.inc` requires the extension: SourceMod refuses to
load the plugin when the extension is missing.

To make the extension optional, undefine `REQUIRE_EXTENSIONS` before the include and define it
again after. The plugin then loads without the extension, and must check that it is there before
calling any native:

```sourcepawn
#undef REQUIRE_EXTENSIONS
#include <tf2director>
#define REQUIRE_EXTENSIONS

bool HasDirector() {
	return LibraryExists("tf2director");
}
```

`tf2director.inc` does not include any other file. The `PlayerSample.class` field is declared `any`
so that `tf2.inc` is not required; whether your plugin needs the `tf2` extension is decided by your
own `#include <tf2>`.

## One director per server

The extension holds a single director. `TF2Director_Reset` creates a new one for the current map,
and the plugin that called it last **drives** the director. When that plugin unloads, the director
goes with it: an open timeline log is closed, and every native except `TF2Director_Reset` raises an
error until a plugin calls `TF2Director_Reset` again.

Call `TF2Director_Reset` in `OnMapStart`, so that every map starts with a fresh director.

## The life of a map

A plugin drives the director through five kinds of calls:

| When | Calls | Section |
|---|---|---|
| At the map's start | `TF2Director_Reset`, `TF2Director_SetSettings`, `TF2Director_AddCamera`, `TF2Director_AddControlPoint` | [Setting up the map](#setting-up-the-map) |
| When a game event happens | `TF2Director_AddFact` | [Facts](#facts) |
| Twice a second | `TF2Director_AddSample`, `TF2Director_AddObjective` | [Samples](#samples) |
| Every server tick | `TF2Director_SetRigSubject`, `TF2Director_StepRigs`, `TF2Director_GetRigPose` | [Moving the causal rigs](extension-broadcasting.md#moving-the-causal-rigs) |
| Four times a second | `TF2Director_Decide`, `TF2Director_StartShot`, `TF2Director_FinishStep` | [The director step](#the-director-step) |

The [example plugin](#a-complete-example-plugin) below shows the map setup (without cameras and
control points), kill facts, player samples and the director step together. [Broadcasting shots and
moving rigs](extension-broadcasting.md) covers what it leaves out: sending shots to spectators and
the camera rigs' entities.

### Setting up the map

Create the director, give it the settings, then the map's cameras:

```sourcepawn
public void OnMapStart() {
	char map[64];
	GetCurrentMap(map, sizeof(map));
	TF2Director_Reset(map, GetTickInterval());

	float leadTime = 2.0;        // cut this long before the event a shot frames
	float minShot = 4.0;         // shortest shot, unless an event forces a cut
	float maxShot = 10.0;        // longest shot before the director reconsiders
	bool mapCameras = true;      // use the map's observer cameras for fixed shots
	float captureRadius = 700.0; // players this near a point count for a capture shot
	int capturePush = 4;         // attackers near a point that force a capture shot
	bool plannedRigs = true;     // rig shots on the planned rigs (needs stvcameras)
	float rigMaxFlight = 4.0;    // a planned camera flies at most this long, else it jumps
	TF2Director_SetSettings(leadTime, minShot, maxShot, mapCameras, captureRadius, capturePush, plannedRigs,
	                        rigMaxFlight);

	int entity = -1;
	while ((entity = FindEntityByClassname(entity, "info_observer_point")) != -1) {
		if (GetEntProp(entity, Prop_Data, "m_bDisabled") != 0) {
			continue;
		}
		MapCamera camera;
		camera.entity = entity;
		GetEntPropVector(entity, Prop_Data, "m_vecAbsOrigin", camera.origin);
		GetEntPropVector(entity, Prop_Data, "m_angAbsRotation", camera.angles);
		camera.fov = GetEntPropFloat(entity, Prop_Data, "m_flFOV");
		camera.welcome = GetEntProp(entity, Prop_Data, "m_bDefaultWelcome") != 0;
		camera.point = NO_POINT;  // or the index of its associated control point
		TF2Director_AddCamera(camera);
	}
}
```

The values above are the defaults; the etf2l-director plugin reads them from its console
variables. A camera's `point` links it to a control point, so the director can use it for shots of
that point; the etf2l-director plugin resolves the camera's `m_iszAssociateTeamEntityName` to the
point's index.

The control points come from the objective resource, which the game may set up only some time
after the map starts. Give them to the director whenever their number changes, for example before
every objective sample. The objective samples already stored are kept:

```sourcepawn
void SyncControlPoints() {
	int resource = FindEntityByClassname(-1, "tf_objective_resource");
	int count = resource == -1 ? 0 : GetEntProp(resource, Prop_Send, "m_iNumControlPoints");
	if (count > MAX_CONTROL_POINTS) {
		count = MAX_CONTROL_POINTS;
	}
	if (count == TF2Director_ControlPointCount()) {
		return;
	}
	TF2Director_ClearControlPoints();
	for (int index = 0; index < count; index++) {
		float position[3];
		GetEntPropVector(resource, Prop_Send, "m_vCPPositions", position, index);
		TF2Director_AddControlPoint(position);
	}
}
```

### Facts

Turn each game event into a fact, stamped with the current server tick. A kill:

```sourcepawn
public void Event_PlayerDeath(Event event, const char[] name, bool dontBroadcast) {
	int victim = GetClientOfUserId(event.GetInt("userid"));
	int attacker = GetClientOfUserId(event.GetInt("attacker"));
	int assister = GetClientOfUserId(event.GetInt("assister"));
	if (victim <= 0 || attacker <= 0 || attacker == victim) {
		return;
	}
	TF2Director_AddFact(GetGameTickCount(), FactKind_Kill, attacker, victim, assister, NO_POINT,
	                    GetClientTeam(attacker), event.GetInt("customkill"));
}
```

The director uses eleven kinds of facts, from kills and ubers to captures and blast jumps.
[`FactKind`](natives.md#factkind) lists the game event each comes from and what each argument
holds.

### Samples

Twice a second, read every player into a `PlayerSample`:

```sourcepawn
void SamplePlayers(int tick) {
	for (int client = 1; client <= MaxClients; client++) {
		if (!IsClientInGame(client) || IsClientSourceTV(client) || IsClientReplay(client)) {
			continue;
		}
		PlayerSample sample;
		sample.tick = tick;
		GetClientAbsOrigin(client, sample.origin);
		sample.health = GetClientHealth(client);
		sample.team = GetClientTeam(client);
		sample.class = TF2_GetPlayerClass(client);
		sample.alive = IsPlayerAlive(client);
		sample.healers = GetEntProp(client, Prop_Send, "m_nNumHealers");
		if (sample.class == TFClass_Medic) {
			int medigun = GetPlayerWeaponSlot(client, TFWeaponSlot_Secondary);
			if (medigun > 0 && HasEntProp(medigun, Prop_Send, "m_flChargeLevel")) {
				sample.uberCharge = GetEntPropFloat(medigun, Prop_Send, "m_flChargeLevel");
			}
		}
		float eyeAngles[3];
		GetClientEyeAngles(client, eyeAngles);
		sample.angles[0] = eyeAngles[0];
		sample.angles[1] = eyeAngles[1];
		sample.onGround = (GetEntityFlags(client) & FL_ONGROUND) != 0;
		TF2Director_AddSample(client, sample);
	}
}
```

And the control points into an `ObjectiveSample`. This simplified version takes the point being
captured as the contested one, and the first point owned by another team than point 0's as the
front line; the etf2l-director plugin also weighs teams standing in a point's zone and locked
points:

```sourcepawn
void SampleObjective(int tick) {
	SyncControlPoints();
	int resource = FindEntityByClassname(-1, "tf_objective_resource");
	int count = resource == -1 ? 0 : GetEntProp(resource, Prop_Send, "m_iNumControlPoints");
	if (count > MAX_CONTROL_POINTS) {
		count = MAX_CONTROL_POINTS;
	}

	ObjectiveSample sample;
	sample.tick = tick;
	sample.contestedPoint = NO_POINT;
	sample.frontlinePoint = count > 0 ? 0 : NO_POINT;
	sample.roundActive = GameRules_GetRoundState() == RoundState_RoundRunning;
	for (int index = 0; index < count; index++) {
		sample.owners[index] = GetEntProp(resource, Prop_Send, "m_iOwner", _, index);
		sample.cappingTeams[index] = GetEntProp(resource, Prop_Send, "m_iCappingTeam", _, index);
		if (sample.contestedPoint == NO_POINT && sample.cappingTeams[index] != 0) {
			sample.contestedPoint = index;
		}
		if (sample.frontlinePoint == 0 && index > 0 && sample.owners[index] != sample.owners[0]) {
			sample.frontlinePoint = index;
		}
	}
	if (sample.contestedPoint == NO_POINT) {
		sample.contestedPoint = sample.frontlinePoint;
	}
	TF2Director_AddObjective(sample);
}
```

Call both from one repeating timer, so players and objective share a tick:

```sourcepawn
public Action Timer_Sample(Handle timer) {
	int tick = GetGameTickCount();
	SampleObjective(tick);
	SamplePlayers(tick);
	return Plugin_Continue;
}
```

### The director step

Four times a second, decide for the broadcast tick, put the shot on air, and finish the step:

```sourcepawn
void DirectorStep(int broadcastTick, float tvDelay) {
	TF2Director_PruneHistory(broadcastTick);
	TF2Director_SetBroadcastDelay(tvDelay);

	Shot shot;
	DirectorDecision decision = TF2Director_Decide(broadcastTick, shot);
	if (decision != DirectorDecision_Keep) {
		TF2Director_StartShot(GetGameTickCount());
		// Broadcast the shot here, or call TF2Director_ForgetCurrentShot when it cannot be shown.
	}
	TF2Director_FinishStep(broadcastTick);
}
```

- `TF2Director_Decide` decides. Nothing is on air yet; a decided shot waits.
- `TF2Director_StartShot` puts the waiting shot on air and writes it into the timeline log. If the
  shot cannot be broadcast, call `TF2Director_ForgetCurrentShot` instead, and the director decides
  again at the next step.
- `TF2Director_FinishStep` ends the step. Call it every time, also after `Keep`: with planned rigs,
  it plans the rest of the shot on air.

Sending the shot to spectators, deciding a little ahead of the broadcast tick and the rig entities
are on their own page: [broadcasting shots and moving rigs](extension-broadcasting.md).

## A complete example plugin

This plugin runs the director as a dry run: it feeds it kills and player samples and prints every
cut it would make, without broadcasting anything. It leaves out the rigs, the objective and the
map cameras, so the director chooses only between player shots. It compiles as it stands against
SourceMod 1.12 and `tf2director.inc`.

```sourcepawn
#include <sourcemod>
#include <sdktools>
#include <tf2>
#include <tf2_stocks>
#include <tf2director>

#pragma semicolon 1
#pragma newdecls required

public Plugin myinfo = {
	name = "Director dry run",
	author = "example",
	description = "Prints the shots the director would broadcast",
	version = "1.0.0",
	url = ""
};

ConVar g_TvDelay;

public void OnPluginStart() {
	g_TvDelay = FindConVar("tv_delay");
	HookEvent("player_death", Event_PlayerDeath);
	CreateTimer(0.5, Timer_Sample, _, TIMER_REPEAT);
	CreateTimer(0.25, Timer_Direct, _, TIMER_REPEAT);
}

public void OnMapStart() {
	char map[64];
	GetCurrentMap(map, sizeof(map));
	TF2Director_Reset(map, GetTickInterval());

	// lead time, shortest and longest shot, map cameras, capture radius and
	// push, planned rigs, longest planned flight
	TF2Director_SetSettings(2.0, 4.0, 10.0, true, 700.0, 4, false, 4.0);
}

public void Event_PlayerDeath(Event event, const char[] name, bool dontBroadcast) {
	int victim = GetClientOfUserId(event.GetInt("userid"));
	int attacker = GetClientOfUserId(event.GetInt("attacker"));
	int assister = GetClientOfUserId(event.GetInt("assister"));
	if (victim <= 0 || attacker <= 0 || attacker == victim) {
		return;
	}
	TF2Director_AddFact(GetGameTickCount(), FactKind_Kill, attacker, victim, assister, NO_POINT,
	                    GetClientTeam(attacker), event.GetInt("customkill"));
}

public Action Timer_Sample(Handle timer) {
	int tick = GetGameTickCount();
	for (int client = 1; client <= MaxClients; client++) {
		if (!IsClientInGame(client) || IsClientSourceTV(client)) {
			continue;
		}
		PlayerSample sample;
		sample.tick = tick;
		GetClientAbsOrigin(client, sample.origin);
		sample.health = GetClientHealth(client);
		sample.team = GetClientTeam(client);
		sample.class = TF2_GetPlayerClass(client);
		sample.alive = IsPlayerAlive(client);
		float angles[3];
		GetClientEyeAngles(client, angles);
		sample.angles[0] = angles[0];
		sample.angles[1] = angles[1];
		sample.onGround = (GetEntityFlags(client) & FL_ONGROUND) != 0;
		TF2Director_AddSample(client, sample);
	}
	return Plugin_Continue;
}

public Action Timer_Direct(Handle timer) {
	float delay = g_TvDelay.FloatValue;
	int broadcastTick = GetGameTickCount() - RoundToFloor(delay / GetTickInterval());
	if (broadcastTick <= 0) {
		return Plugin_Continue;
	}

	TF2Director_PruneHistory(broadcastTick);
	TF2Director_SetBroadcastDelay(delay);

	Shot shot;
	DirectorDecision decision = TF2Director_Decide(broadcastTick, shot);
	if (decision != DirectorDecision_Keep) {
		TF2Director_StartShot(GetGameTickCount());
		if (decision == DirectorDecision_Cut) {
			char kind[16];
			ShotKindName(shot.kind, kind, sizeof(kind));
			PrintToServer("[director] tick %d: %s on %d for %.1fs (%s)", broadcastTick, kind, shot.target,
			              shot.duration, shot.reason);
		}
	}
	TF2Director_FinishStep(broadcastTick);
	return Plugin_Continue;
}
```

The plugin computes the broadcast tick from `tv_delay` itself. A real director plugin reads it from
SourceTV, for example with SourceTV Manager's `SourceTV_GetBroadcastTick`, so that it matches what
spectators see exactly.

## The timeline log

When SourceTV starts recording a demo, open a timeline log next to it; every fact, sample, shot
and rig sample is written into it until it is closed:

```sourcepawn
public void SourceTV_OnStartRecording(int instance, const char[] filename) {
	char map[64];
	GetCurrentMap(map, sizeof(map));
	if (!TF2Director_OpenLog(filename, GetGameTickCount(), SourceTV_GetDelay(), GetTickInterval(), map)) {
		LogError("Cannot open the timeline log of %s", filename);
	}
}

public void SourceTV_OnStopRecording(int instance, const char[] filename, int recordingtick) {
	if (!TF2Director_CloseLog()) {
		LogError("The timeline log of %s is incomplete (disk full?)", filename);
	}
}
```

For `demos/match.dem` the log is `demos/match.timeline.jsonl`, relative to the game folder.
`TF2Director_CloseLog` returns false when lines were lost, for example on a full disk. See
[the timeline log](timeline-log.md) for the format.

## Replaying a log on the server

`TF2Director_Replay` replays a timeline log with a director of its own, on the current map's
cameras and control points and the live director's settings. The live director is not touched.

```sourcepawn
void ReplayMatch() {
	DirectorReplay run;
	DirectorReplayResult result = TF2Director_Replay("demos/match.timeline.jsonl",
	                                                 "demos/match.timeline.jsonl.replay.jsonl",
	                                                 GetGameTickCount(), run);
	if (result == DirectorReplay_Done) {
		PrintToServer("Replayed ticks %d-%d of %s: %d cuts", run.firstTick, run.lastTick, run.map, run.cuts);
	} else if (result == DirectorReplay_CannotRead) {
		PrintToServer("Cannot read the timeline log");
	} else if (result == DirectorReplay_CannotWrite) {
		PrintToServer("Cannot write the whole output (disk full?)");
	} else if (result == DirectorReplay_TooLong) {
		PrintToServer("The log spans more than a day of ticks; it is damaged");
	}
}
```

The replay runs at once, on the server's main thread. The server stands still until it is done:
about one to two seconds for a 20 minute match with the tool's BSP traces, possibly longer with
the engine's. Replay only while nobody plays or watches; the etf2l-director plugin refuses to
replay while SourceTV records.

Replay on the map the log was recorded on. The cameras, the control points and every trace come
from the map that is loaded.

## Errors

Every native checks its arguments. A wrong argument raises a native error, and the native changes
and writes nothing. These are errors:

- calling any native except `TF2Director_Reset` before the first reset, or after the driving
  plugin unloaded;
- calling a native with another argument count than the extension's, which happens when the
  plugin was compiled against another version of `tf2director.inc`;
- passing an enum struct of another size than the extension's;
- passing an array or string that lies outside the plugin's memory;
- passing a value out of range. Every tick a native stores or steps to must lie in 0 to 2^30,
  every float of a position, an angle or an enum struct must be finite, and each native lists its
  own ranges in the [natives reference](natives.md).

Some values pass the extension unchecked, because the library checks them where it uses them: a
fact's actor, affected, amount, point, team and detail, a sample's health, team, class and healers,
a camera's entity and point, and a shot's targets and rig. A value the library cannot use, such as
a target that is not a player, is ignored there rather than raising an error.

Send facts and samples in tick order. A late one is stored after the others of its tick. The
timeline log still writes it in the order of the calls, and a replay sorts it the same way the
live director did.

## Performance

A director step (`TF2Director_Decide`, `TF2Director_StartShot` and `TF2Director_FinishStep`
together) usually takes well under a millisecond. The heaviest steps are planned rigs searching new
routes, and their tracing is bounded by a budget of 60000 traces per step, which measurements on a
test server put at roughly 100 ms of engine traces. `TF2Director_GetStepTimes` reports the median,
99th percentile and maximum of the current map's steps:

```sourcepawn
void PrintStepTimes() {
	float median, p99, max;
	int steps = TF2Director_GetStepTimes(median, p99, max);
	PrintToServer("%d steps: median %.2f ms, p99 %.2f ms, max %.2f ms", steps, median, p99, max);
}
```

On a test server with 12 bots and a 10 second delay, the median step took 0.01 ms, the 99th
percentile 4 to 8 ms and the slowest step 8 to 104 ms over a map. See
[results](results.md#cost-of-a-director-step).

## See also

- [Broadcasting shots and moving rigs](extension-broadcasting.md), the plugin's other half.
- [Natives reference](natives.md), every native, enum struct and constant.
- [How the director works](how-it-works.md), the ideas behind the natives.
- The [etf2l-director](https://github.com/ETF2L/plugins/tree/master/etf2l-director) plugin, a
  complete director plugin built on this extension.
