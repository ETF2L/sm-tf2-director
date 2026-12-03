# Broadcasting shots and moving rigs

The extension decides what spectators should see; the plugin makes them see it. This page shows the
plugin's side: queuing the shots until SourceTV reaches them, sending them through SourceTV
Manager, and spawning and moving the camera rigs' entities. Read [the extension guide](extension.md)
first.

The code on this page extends the [example plugin](extension.md#a-complete-example-plugin) of the
extension guide into a broadcasting director: it replaces the example's `Timer_Direct`, and its
`OnPluginStart` and `OnMapStart` are merged into the example's. Map setup, facts and samples stay
as the guide shows them. The code compiles against SourceMod 1.12, `tf2director.inc`, SourceTV
Manager's `sourcetvmanager.inc` and stvcameras' `stvcameras.inc`.

## Contents

- [What you need](#what-you-need)
- [The director step with a pre-roll](#the-director-step-with-a-pre-roll)
- [Queuing and sending shots](#queuing-and-sending-shots)
- [Fixed shots after fixed shots](#fixed-shots-after-fixed-shots)
- [Spawning rig entities](#spawning-rig-entities)
- [Moving the causal rigs](#moving-the-causal-rigs)
- [Placing the planned rigs](#placing-the-planned-rigs)
- [See also](#see-also)

## What you need

| Extension | Needed for |
|---|---|
| [SourceTV Manager](https://github.com/peace-maker/sourcetvmanager) | The broadcast tick, `tv_delay`, sending shots (`SourceTV_ForceChaseCameraShot`, `SourceTV_ForceFixedCameraShot`) and the recording callbacks. |
| [stvcameras](https://github.com/ETF2L/sm-stv-cameras) | Planned rigs on a live server: it moves entities inside the frames SourceTV holds back for `tv_delay`, tick by tick, before spectators receive them. Without it, call `TF2Director_SetSettings` with `plannedRigs` false. |

```sourcepawn
#include <sourcemod>
#include <sdktools>
#include <sdkhooks>
#include <sourcetvmanager>
#include <stvcameras>
#include <tf2director>

#pragma semicolon 1
#pragma newdecls required
```

## The director step with a pre-roll

Spectators see the broadcast tick. If the director decided exactly for that tick, its shot would
reach them a moment late, and a planned rig would not yet be in place when the cut comes. So the
plugin decides a short **pre-roll** ahead, here a quarter of a second, and queues the result:

```sourcepawn
#define PREROLL_SECONDS 0.25
#define HOLD_MARGIN_SECONDS 1.0

enum struct QueuedBroadcast {
	int broadcastTick;
	float holdSeconds;
	Broadcast broadcast;
}

ArrayList g_Queue;

public void OnPluginStart() {
	g_Queue = new ArrayList(sizeof(QueuedBroadcast));
	CreateTimer(0.25, Timer_Direct, _, TIMER_REPEAT);
}

public Action Timer_Direct(Handle timer) {
	if (!SourceTV_IsActive()) {
		return Plugin_Continue;
	}
	int broadcastTick = SourceTV_GetBroadcastTick();
	if (broadcastTick <= 0) {
		return Plugin_Continue;
	}

	// Decide a pre-roll ahead of the broadcast; that leaves less of the future.
	int prerollTicks = RoundToCeil(PREROLL_SECONDS / GetTickInterval());
	float preroll = float(prerollTicks) * GetTickInterval();
	float delay = SourceTV_GetDelay();
	TF2Director_PruneHistory(broadcastTick);
	TF2Director_SetBroadcastDelay(delay > preroll ? delay - preroll : 0.0);

	int decidedTick = broadcastTick + prerollTicks;
	Shot shot;
	DirectorDecision decision = TF2Director_Decide(decidedTick, shot);
	if (decision != DirectorDecision_Keep) {
		bool afterFixedShot = IsFixedShotOnAir();  // asked before StartShot replaces it
		TF2Director_StartShot(GetGameTickCount());
		if (!QueueShot(shot, afterFixedShot, decidedTick)) {
			TF2Director_ForgetCurrentShot();
		}
	}
	TF2Director_FinishStep(decidedTick);
	PlacePlannedPoses(broadcastTick, decidedTick);
	return Plugin_Continue;
}

bool IsFixedShotOnAir() {
	Shot shot;
	ShotOnAir onAir;
	return TF2Director_GetCurrentShot(shot, onAir) && shot.kind == ShotKind_Fixed;
}
```

The broadcast delay passed to the director is `tv_delay` minus the pre-roll, because the decision
for `decidedTick` sees that much less of the future.

## Queuing and sending shots

`TF2Director_ShotBroadcasts` turns a shot into one or two director commands. The plugin queues them
with the tick they were decided for, and sends each once SourceTV's broadcast reaches it:

```sourcepawn
bool QueueShot(const Shot shot, bool afterFixedShot, int broadcastTick) {
	int rigCamera = -1;
	int rigLook = -1;
	int rig, pair, sceneStartTick;
	if (shot.kind == ShotKind_Rig && TF2Director_GetPlannedShot(rig, pair, sceneStartTick)) {
		PlannedEntitiesOf(rig, pair, rigCamera, rigLook);  // a planned rig shot
	} else if (shot.kind == ShotKind_Rig) {
		RigEntitiesOf(shot.rig, rigCamera, rigLook);       // a causal rig shot
	}
	int modeResetTarget = afterFixedShot ? ModeResetTarget() : -1;

	Broadcast broadcasts[MAX_SHOT_BROADCASTS];
	int count = TF2Director_ShotBroadcasts(shot, afterFixedShot, modeResetTarget, rigCamera, rigLook,
	                                       broadcasts[0], broadcasts[1]);
	for (int index = 0; index < count; index++) {
		QueuedBroadcast queued;
		queued.broadcastTick = broadcastTick;
		queued.holdSeconds = shot.duration + HOLD_MARGIN_SECONDS;
		queued.broadcast = broadcasts[index];
		g_Queue.PushArray(queued);
	}
	return count > 0;
}

public void OnGameFrame() {
	StepCausalRigs();
	if (!SourceTV_IsActive()) {
		return;
	}
	int broadcastTick = SourceTV_GetBroadcastTick();
	while (g_Queue.Length > 0) {
		QueuedBroadcast queued;
		g_Queue.GetArray(0, queued);
		if (queued.broadcastTick > broadcastTick) {
			return;
		}
		g_Queue.Erase(0);
		Send(queued.broadcast, queued.holdSeconds);
	}
}

bool Send(const Broadcast broadcast, float holdSeconds) {
	if (broadcast.isFixed) {
		float position[3];
		position = broadcast.position;
		float angles[3];
		angles = broadcast.angles;
		return SourceTV_ForceFixedCameraShot(position, angles, broadcast.target, broadcast.fov, holdSeconds);
	}
	return SourceTV_ForceChaseCameraShot(broadcast.target1, broadcast.target2, broadcast.distance, broadcast.phi,
	                                     broadcast.theta, broadcast.inEye, holdSeconds);
}
```

A forced shot also holds SourceTV's own director off for `holdSeconds`. Holding it a second longer
than the shot lasts keeps the engine's director from cutting in before the next step.

When `TF2Director_ShotBroadcasts` returns 0, the shot cannot be shown, typically a rig shot whose
rig has no entities yet. `QueueShot` then returns false, and the step forgets the shot with
`TF2Director_ForgetCurrentShot`, so the director decides again at the next step.

## Fixed shots after fixed shots

The TF2 client applies a fixed shot's angles and field of view only when it switches into fixed
mode from another mode. Sent one after another, the second fixed shot would keep the first one's
field of view and turn slowly towards its angles.

`TF2Director_ShotBroadcasts` therefore puts a chase shot before a fixed shot that follows a fixed
shot, in the same frame. The client never renders it. It needs a target any chase shot may have,
`modeResetTarget`:

```sourcepawn
// Any entity a chase shot may target: here the first player in the game.
int ModeResetTarget() {
	for (int client = 1; client <= MaxClients; client++) {
		if (IsClientInGame(client) && !IsClientSourceTV(client)) {
			return client;
		}
	}
	return -1;
}
```

The etf2l-director plugin prefers the wide rig's camera entity, so the reset never points at a
player.

## Spawning rig entities

A rig shot is a chase shot on two entities: the camera entity, and a look entity the camera points
at. They must be visible to SourceTV's client, or it does not interpolate them, yet invisible to
spectators. A small stock model with zero alpha, sent only to SourceTV, does both:

```sourcepawn
#define RIG_MODEL "models/items/ammopack_small.mdl"

int g_RigCamera[RIG_COUNT] = {INVALID_ENT_REFERENCE, ...};
int g_RigLook[RIG_COUNT] = {INVALID_ENT_REFERENCE, ...};
int g_PlannedCamera[PLANNED_RIG_TYPES][PLANNED_RIG_PAIRS];
int g_PlannedLook[PLANNED_RIG_TYPES][PLANNED_RIG_PAIRS];
int g_LastRigTick;

public void OnMapStart() {
	g_Queue.Clear();  // the old map's ticks mean nothing on the new one
	PrecacheModel(RIG_MODEL, true);
	g_LastRigTick = 0;
	// Causal rig entities are spawned when their rig starts running.
	for (int rig = 0; rig < RIG_COUNT; rig++) {
		g_RigCamera[rig] = INVALID_ENT_REFERENCE;
		g_RigLook[rig] = INVALID_ENT_REFERENCE;
	}
	// Planned rig entities are spawned at once, two pairs per planned rig.
	for (int type = 0; type < PLANNED_RIG_TYPES; type++) {
		for (int pair = 0; pair < PLANNED_RIG_PAIRS; pair++) {
			g_PlannedCamera[type][pair] = SpawnRigEntity();
			g_PlannedLook[type][pair] = SpawnRigEntity();
		}
	}
}

// An invisible entity that only SourceTV receives.
int SpawnRigEntity() {
	int entity = CreateEntityByName("prop_dynamic_override");
	if (entity == -1) {
		return INVALID_ENT_REFERENCE;
	}
	DispatchKeyValue(entity, "model", RIG_MODEL);
	DispatchKeyValue(entity, "solid", "0");
	DispatchKeyValue(entity, "disableshadows", "1");
	DispatchKeyValue(entity, "rendermode", "1");
	DispatchKeyValue(entity, "renderamt", "0");
	DispatchSpawn(entity);
	SDKHook(entity, SDKHook_SetTransmit, Hook_OnlySourceTV);
	return EntIndexToEntRef(entity);
}

public Action Hook_OnlySourceTV(int entity, int client) {
	return IsClientSourceTV(client) ? Plugin_Continue : Plugin_Handled;
}

bool RigEntitiesOf(int rig, int &camera, int &look) {
	if (rig < 0 || rig >= RIG_COUNT) {
		return false;
	}
	camera = EntRefToEntIndex(g_RigCamera[rig]);
	look = EntRefToEntIndex(g_RigLook[rig]);
	return camera > 0 && look > 0;
}

bool PlannedEntitiesOf(int rig, int pair, int &camera, int &look) {
	int type = rig - PLANNED_RIG_FIRST;
	if (type < 0 || type >= PLANNED_RIG_TYPES || pair < 0 || pair >= PLANNED_RIG_PAIRS) {
		return false;
	}
	camera = EntRefToEntIndex(g_PlannedCamera[type][pair]);
	look = EntRefToEntIndex(g_PlannedLook[type][pair]);
	return camera > 0 && look > 0;
}
```

Spawn a rig's entities before any shot needs them, and keep them for the rest of the map. An entity
spawned only when a shot needs it reaches spectators `tv_delay` seconds later, and the camera would
freeze until then. The causal rigs' entities are spawned when the rig starts running, the planned
rigs' at the map's start.

## Moving the causal rigs

The causal rigs are stepped every server tick, from the players' eyes. After the step, every
running rig has a pose for its two entities:

```sourcepawn
void StepCausalRigs() {
	int tick = GetGameTickCount();
	float dt = g_LastRigTick == 0 ? GetTickInterval() : float(tick - g_LastRigTick) * GetTickInterval();
	g_LastRigTick = tick;

	for (int client = 1; client <= MaxClients; client++) {
		if (!IsClientInGame(client) || IsClientSourceTV(client) || GetClientTeam(client) < 2) {
			continue;
		}
		float eye[3], eyeAngles[3], angles[2];
		GetClientEyePosition(client, eye);
		GetClientEyeAngles(client, eyeAngles);
		angles[0] = eyeAngles[0];
		angles[1] = eyeAngles[1];
		TF2Director_SetRigSubject(client, IsPlayerAlive(client), (GetEntityFlags(client) & FL_ONGROUND) != 0, eye,
		                          angles);
	}
	TF2Director_StepRigs(tick, dt);

	for (int rig = 0; rig < RIG_COUNT; rig++) {
		float origin[3], look[3];
		bool jumped;
		if (!TF2Director_GetRigPose(rig, origin, look, jumped)) {
			continue;
		}
		if (EntRefToEntIndex(g_RigCamera[rig]) <= 0) {
			g_RigCamera[rig] = SpawnRigEntity();
			g_RigLook[rig] = SpawnRigEntity();
		}
		// The client adds its view height to both chase targets.
		origin[2] -= RIG_VIEW_HEIGHT;
		look[2] -= RIG_VIEW_HEIGHT;
		MoveRigEntity(EntRefToEntIndex(g_RigCamera[rig]), origin);  // see below for `jumped`
		MoveRigEntity(EntRefToEntIndex(g_RigLook[rig]), look);
	}
}

void MoveRigEntity(int entity, const float position[3]) {
	if (entity <= 0) {
		return;
	}
	TeleportEntity(entity, position, NULL_VECTOR, NULL_VECTOR);
}
```

`MoveRigEntity` is the simplest version, and it has a flaw you will see: `TeleportEntity` marks the
entity as teleported, so the client stops interpolating it and the camera steps from snapshot to
snapshot. For smooth motion, move the entities with the game's `CBaseEntity::SetAbsOrigin` and
teleport only when `jumped` is true, and give them the simulation time of the players they follow.
The etf2l-director plugin does both, through gamedata; its [camera rigs
documentation](https://github.com/ETF2L/plugins/blob/master/etf2l-director/docs/camera-rigs.md)
explains why.

## Placing the planned rigs

With planned rigs on, a rig shot's camera is not stepped per tick. After every
`TF2Director_FinishStep`, the planned shot on air has a plan of poses up to 10 seconds ahead.
`Timer_Direct` then calls `PlacePlannedPoses`, which places the poses into the frames SourceTV
holds back and is about to send:

```sourcepawn
void PlacePlannedPoses(int broadcastTick, int decidedTick) {
	int rig, pair, sceneStartTick;
	if (!TF2Director_GetPlannedShot(rig, pair, sceneStartTick)) {
		return;
	}
	// A new scene starts at the broadcast tick; a running one from where the last step stopped.
	int fromTick = sceneStartTick == decidedTick ? broadcastTick : decidedTick;
	int toTick = decidedTick + RoundToCeil(0.5 / GetTickInterval());
	for (int tick = fromTick; tick <= toTick; tick++) {
		float origin[3], look[3];
		if (!TF2Director_GetPlannedPose(tick, origin, look)) {
			continue;
		}
		origin[2] -= RIG_VIEW_HEIGHT;
		look[2] -= RIG_VIEW_HEIGHT;
		int camera, lookEntity;
		if (PlannedEntitiesOf(rig, pair, camera, lookEntity)) {
			StvCameras_SetOrigin(camera, tick, origin);
			StvCameras_SetOrigin(lookEntity, tick, look);
		}
	}
}
```

Each planned rig has two pairs of entities (`PLANNED_RIG_PAIRS`). A new scene takes the pair the
previous scene of the same type did not use, so a cut never moves the camera spectators are
watching. `QueueShot` above passes that pair's entities as `rigCamera` and `rigLook` to
`TF2Director_ShotBroadcasts` whenever `TF2Director_GetPlannedShot` reports a planned shot.

`StvCameras_SetOrigin` returns false for a frame already sent. Placing the poses half a second
ahead, from where the last step stopped, keeps every frame covered while it is still held.

## See also

- [The extension guide](extension.md) for feeding the director.
- [Natives reference](natives.md) for every native used here.
- [How the director works](how-it-works.md#camera-rigs) for what rigs are and why they are built
  from entities.
