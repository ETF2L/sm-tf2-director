/**
 * Copyright 2026 ETF2L Contributors, Dave
 *
 * tf2director: a SourceTV director's cut policy and camera rigs, the C++
 * director library, for the etf2l-director plugin. The plugin keeps what
 * needs the engine or SourceMod (game events, the players' and the objective
 * resource's reads, the rig entities, SourceTV Manager, the demo); the
 * extension keeps the stores (facts, player and objective samples, rig
 * samples), the map's cameras and control points, the shot on air, the
 * timeline log and the decisions, made on the engine's traces.
 *
 * There is one director per server, driven by prefixed natives. Every native
 * but TF2Director_Reset needs a director: TF2Director_Reset at the map's
 * start makes one for the map. One plugin drives the director: the one that
 * called TF2Director_Reset last. When that plugin unloads, its director goes
 * with it (an open timeline log is closed), and every other native is a
 * native error until a plugin resets anew.
 *
 * Wrong arguments are native errors, and nothing is changed or written: an
 * argument count other than the declaration's (a plugin compiled against
 * another tf2director.inc), an enum struct of another size, an array or
 * string outside the plugin's memory, and the values the natives below name
 * under @error. Every tick that is stored or stepped to must be 0 to 2^30
 * (the ticks a timeline log keeps), every float of a position, an angle or an
 * enum struct finite.
 *
 * The enum structs below are passed to the natives as any[] with their size,
 * which the extension checks: change them only together with the extension.
 *
 * Without REQUIRE_EXTENSIONS defined before this include, the natives are
 * optional: the plugin loads without the extension, and must not call them
 * then (LibraryExists("tf2director")). This include needs no other: whether
 * the tf2 extension is required is up to the plugin's own #include <tf2>.
 */

#if defined _tf2director_included
#endinput
#endif
#define _tf2director_included

#define NO_POINT -1
#define NO_CAMERA -1
#define NO_RIG -1
#define MAX_CONTROL_POINTS 8

// Rig 0 is the wide rig, rig N for a client N follows that player, and the
// point rig comes after the clients' rigs.
#define RIG_WIDE 0
#define RIG_POINT (MAXPLAYERS + 1)
#define RIG_COUNT (MAXPLAYERS + 2)
// The planned rigs follow the causal ones, one per type: follow, wide, point,
// rollout, jump and push. Each has two camera/look pairs, 0 and 1.
#define PLANNED_RIG_FIRST RIG_COUNT
#define PLANNED_RIG_TYPES 6
#define PLANNED_RIG_PAIRS 2
// The HLTV client adds the view height to both chase targets.
#define RIG_VIEW_HEIGHT 72.0

#define SHOT_REASON_LENGTH 32
#define MAX_SHOT_BROADCASTS 2

enum FactKind {
	FactKind_Kill,       // actor killed affected, amount is the assister or 0, detail the customkill
	FactKind_Damage,     // actor damaged affected by amount
	FactKind_UberDeploy, // actor (medic) deployed uber on affected (patient)
	FactKind_MedicDeath, // actor killed affected (medic), amount is the charge percent
	FactKind_CapStart,   // team started capturing point, amount is the capper count
	FactKind_CapBlocked, // actor blocked a capture of point
	FactKind_Captured,   // team captured point
	FactKind_RoundStart,
	FactKind_RoundActive,
	FactKind_RoundWin, // team won the round
	FactKind_Jump,     // actor rocket or sticky jumped
}

enum ShotKind {
	ShotKind_FirstPerson,
	ShotKind_Chase,
	ShotKind_Fixed,
	ShotKind_Rig, // a moving camera rig
}

/** What a director step decided. */
enum DirectorDecision {
	DirectorDecision_Keep,   // the shot on air stays
	DirectorDecision_Extend, // the same view, held anew
	DirectorDecision_Cut,    // another shot
}

enum DirectorReplayResult {
	DirectorReplay_Done,
	DirectorReplay_CannotRead,  // the timeline log cannot be read
	DirectorReplay_CannotWrite, // the output log cannot be written, or not whole
	DirectorReplay_TooLong,     // the log's ticks span more than a day: read, not replayed, nothing written
}

/** A player as the snapshot timer reads them, stamped with the server tick. */
enum struct PlayerSample {
	int tick;
	float origin[3];
	int health;
	int team;
	any class; // a TFClassType; any, so that this include needs no tf2.inc
	bool alive;
	int healers;
	float uberCharge; // 0.0 to 1.0, medics only
	float angles[2];  // eye pitch and yaw
	bool onGround;
}

/** The objective state at one tick, enough for the director's decisions. */
enum struct ObjectiveSample {
	int tick;
	int contestedPoint;
	int frontlinePoint;
	bool roundActive;
	int owners[MAX_CONTROL_POINTS];
	int cappingTeams[MAX_CONTROL_POINTS];
}

/** An enabled info_observer_point. */
enum struct MapCamera {
	int entity;
	float origin[3];
	float angles[3];
	float fov;    // 0 or less becomes 90
	int point;    // associated control point index or NO_POINT
	bool welcome; // the map's default welcome camera
}

/** A complete description of what spectators should see. */
enum struct Shot {
	ShotKind kind;
	int target;        // primary player, or 0 for an untargeted fixed shot
	int target2;       // secondary player for chase shots, 0 for none
	float position[3]; // fixed shots only
	float angles[3];   // fixed shots only, pitch and yaw
	float fov;         // fixed shots only
	int rig;           // rig shots only
	float duration;    // seconds the shot should be held
	char reason[SHOT_REASON_LENGTH];
}

/** The bookkeeping of the shot on air. */
enum struct ShotOnAir {
	int camera; // map camera index, -2 for a computed camera, NO_CAMERA for player and rig shots
	float score;
	int eventTick; // the fact it frames, 0 for fillers
	int startTick; // broadcast ticks
	int endTick;
}

/**
 * One director command a shot broadcasts: an hltv_chase or an hltv_fixed
 * event, with the fields SourceTV Manager's forced shots give it.
 */
enum struct Broadcast {
	bool isFixed;
	// chase: the entity followed, and the one looked at or 0
	int target1;
	int target2;
	int distance;
	int phi;
	int theta;
	bool inEye;
	// fixed: the camera, and the entity it looks at or 0
	float position[3];
	float angles[3];
	float fov;
	int target;
}

/** What a replay read and did. */
enum struct DirectorReplay {
	int firstTick;
	int lastTick;
	int facts;
	int samples;
	int objectives;
	int cuts;
	int rigSamples;
	char map[64];
}

stock void ShotKindName(ShotKind kind, char[] buffer, int maxlen) {
	switch (kind) {
		case ShotKind_FirstPerson: {
			strcopy(buffer, maxlen, "first_person");
		}
		case ShotKind_Chase: {
			strcopy(buffer, maxlen, "chase");
		}
		case ShotKind_Fixed: {
			strcopy(buffer, maxlen, "fixed");
		}
		case ShotKind_Rig: {
			strcopy(buffer, maxlen, "rig");
		}
	}
}

// ------------------------------------------------------------ map, settings

/**
 * Makes a new director for the map: no cameras or control points, the
 * default settings, no broadcast delay, empty stores, nothing on air and the
 * timeline log closed.
 *
 * The calling plugin drives the director from now on.
 *
 * @param map           The map's name.
 * @param tickInterval  The server's tick interval in seconds.
 * @error               A tick interval outside 0.001 to 0.1 (the engine's
 *                      range), or a map name with a quote, a backslash or a
 *                      control character (the timeline log holds it).
 */
native void TF2Director_Reset(const char[] map, float tickInterval);

/**
 * The director's settings, the plugin's cvars; every later decision takes them.
 *
 * @param plannedRigs   Rig shots go on the planned rigs, whose poses the
 *                      plugin writes (TF2Director_GetPlannedPose); false keeps
 *                      them on the causal rigs.
 * @param rigMaxFlight  A planned camera flies within its shot unless the
 *                      flight takes longer than this many seconds; then it
 *                      jumps.
 * @error               A lead time, shortest or longest shot outside 0 to 600
 *                      seconds, a shortest shot longer than the longest, a
 *                      capture radius outside 0 to 65536, a capture push
 *                      outside 0 to MAXPLAYERS or a longest flight outside 0.1
 *                      to 600 seconds (the settings stay as they were).
 */
native void TF2Director_SetSettings(float leadTime, float minShot, float maxShot, bool mapCameras,
                                    float captureRadius, int capturePush, bool plannedRigs,
                                    float rigMaxFlight);

/**
 * tv_delay in seconds: how far the server's present is ahead of the broadcast tick.
 *
 * @error               Seconds outside 0 to 120 (tv_delay's range).
 */
native void TF2Director_SetBroadcastDelay(float seconds);

/**
 * Adds one of the map's cameras, in the map's order.
 *
 * @error               An origin, angle or fov that is not finite.
 */
native void TF2Director_AddCamera(const any[] camera, int size = sizeof(MapCamera));

native int TF2Director_CameraCount();

/** The camera at index. Returns false for an index out of range. */
native bool TF2Director_GetCamera(int index, any[] camera, int size = sizeof(MapCamera));

/** Forgets the map's control points; the objective samples stay. */
native void TF2Director_ClearControlPoints();

/**
 * Adds the map's next control point, by index from 0.
 *
 * @return              Its index.
 * @error               More than MAX_CONTROL_POINTS points, or a position
 *                      that is not finite.
 */
native int TF2Director_AddControlPoint(const float position[3]);

native int TF2Director_ControlPointCount();

/**
 * The map camera that sees the players on the control point.
 *
 * @return              The camera's index, NO_CAMERA if none sees it.
 * @error               A point the director does not have.
 */
native int TF2Director_FindCameraForPoint(int point);

// ------------------------------------------------------------------- stores

/**
 * Adds a fact and writes it into the timeline log when one is open. Facts
 * come in tick order; one older than the newest is inserted after the facts
 * of its tick, while the log keeps the order of the calls (a replay of the log
 * sorts it the same way). actor, affected, amount, point, team and detail are
 * taken as they are.
 *
 * @error               A tick outside 0 to 2^30, or a kind that is no FactKind.
 */
native void TF2Director_AddFact(int tick, FactKind kind, int actor, int affected, int amount, int point, int team,
                                int detail = 0);

native int TF2Director_FactCount();

/** The index of the first fact at or after tick, TF2Director_FactCount() if none. */
native int TF2Director_FirstFactAtOrAfter(int tick);

/**
 * Adds a player sample and writes it into the timeline log when one is open.
 * Samples come in tick order per client; one older than the client's newest is
 * inserted after the client's samples of its tick, as with facts.
 *
 * @error               A client outside 1 to MAXPLAYERS, a tick outside 0 to
 *                      2^30, or an origin, uberCharge or angle that is not
 *                      finite.
 */
native void TF2Director_AddSample(int client, const any[] sample, int size = sizeof(PlayerSample));

/**
 * Adds an objective sample and writes it into the timeline log when one is
 * open. Samples come in tick order; one older than the newest is inserted
 * after the samples of its tick, as with facts.
 *
 * @error               A tick outside 0 to 2^30, a contested or frontline
 *                      point other than NO_POINT or 0 to 7, or an owner or
 *                      capping team other than 0 to 3.
 */
native void TF2Director_AddObjective(const any[] sample, int size = sizeof(ObjectiveSample));

/** The newest objective sample at or before tick. Returns false if there is none. */
native bool TF2Director_GetObjectiveAt(int tick, any[] sample, int size = sizeof(ObjectiveSample));

/**
 * Drops the facts and samples further behind the broadcast tick than the director looks back.
 *
 * @error               A broadcast tick outside 0 to 2^30.
 */
native void TF2Director_PruneHistory(int broadcastTick);

// --------------------------------------------------------------------- rigs

/**
 * The follow rig subject of a client for the next TF2Director_StepRigs: a
 * player on RED or BLU. Clients without one count as absent.
 *
 * @error               A client outside 1 to MAXPLAYERS, or an eye or angle
 *                      that is not finite.
 */
native void TF2Director_SetRigSubject(int client, bool alive, bool onGround, const float eye[3],
                                      const float angles[2]);

/**
 * Steps every rig program to tick, dt seconds after the previous step, the
 * follow rigs from the subjects set since the last step, and takes the rigs'
 * samples when one is due (written into the timeline log when one is open).
 *
 * @return              True when the rigs sampled.
 * @error               A tick outside 0 to 2^30, or a dt that is negative or
 *                      not finite.
 */
native bool TF2Director_StepRigs(int tick, float dt);

/**
 * Where a rig's entities belong after the last TF2Director_StepRigs.
 *
 * @param jumped        Whether the rig jumped since its last sample.
 * @return              False while the rig does not run.
 * @error               A rig outside 0 to RIG_COUNT - 1.
 */
native bool TF2Director_GetRigPose(int rig, float origin[3], float look[3], bool &jumped);

/**
 * How many wide rig spots around look see it at distance, scored with the
 * players the wide rig framed last.
 *
 * @param firstClear    The first clear spot, -1 for none.
 * @error               A look point that is not finite, or a distance that is
 *                      negative or not finite.
 */
native int TF2Director_RigClearChoices(const float look[3], float distance, int &firstClear);

// ----------------------------------------------------------------- director

/**
 * Decides for the broadcast tick. Unless the decision is
 * DirectorDecision_Keep, shot receives the shot to broadcast, which waits:
 * TF2Director_StartShot puts it on air, or TF2Director_ForgetCurrentShot
 * forgets the shot on air when it cannot be broadcast. Every step ends with
 * TF2Director_FinishStep. With planned rigs the poses that went on air before
 * the tick go into the timeline log as rig lines.
 *
 * @error               A broadcast tick outside 0 to 2^30.
 */
native DirectorDecision TF2Director_Decide(int broadcastTick, any[] shot, int size = sizeof(Shot));

/**
 * Puts the shot of the last decision on air and writes its line into the
 * timeline log when one is open.
 *
 * @param serverTick    The server tick the line gives.
 * @error               No decided shot waits, or a server tick outside 0 to
 *                      2^30.
 */
native void TF2Director_StartShot(int serverTick);

/** Forgets the shot on air and the decided shot that waits. */
native void TF2Director_ForgetCurrentShot();

/**
 * Ends the director step of the broadcast tick, after TF2Director_Decide and
 * TF2Director_StartShot: with planned rigs the rest of the planned shot on
 * air is planned anew, at most 10 seconds ahead.
 *
 * @error               A broadcast tick outside 0 to 2^30.
 */
native void TF2Director_FinishStep(int broadcastTick);

/**
 * The planned shot on air, after TF2Director_StartShot put it there.
 *
 * @param rig             Its planned rig, PLANNED_RIG_FIRST to
 *                        PLANNED_RIG_FIRST + PLANNED_RIG_TYPES - 1.
 * @param pair            The rig's entity pair that shows it: a new scene of
 *                        a rig type takes the pair the last one did not.
 * @param sceneStartTick  The broadcast tick its scene went on air at.
 * @return                False while no planned shot is on air.
 */
native bool TF2Director_GetPlannedShot(int &rig, int &pair, int &sceneStartTick);

/**
 * Where the planned shot's camera and look point are at a tick, as a frame
 * shows them: between two planned poses on the line from one to the next
 * (unless the later one jumped), the first pose before the plan, the last
 * after it. Valid until the next TF2Director_FinishStep.
 *
 * @return              False without a planned shot on air, or for a tick
 *                      before the last pose that went on air.
 * @error               A tick outside 0 to 2^30.
 */
native bool TF2Director_GetPlannedPose(int tick, float origin[3], float look[3]);

/**
 * What the map's director steps cost on the game thread (TF2Director_Decide,
 * TF2Director_StartShot and TF2Director_FinishStep of a step together), in
 * milliseconds.
 *
 * @return              The steps counted since TF2Director_Reset; the times
 *                      stay unchanged without any.
 */
native int TF2Director_GetStepTimes(float &median, float &p99, float &max);

/** The shot on air and its bookkeeping. Returns false while there is none. */
native bool TF2Director_GetCurrentShot(any[] shot, any[] onAir, int shotSize = sizeof(Shot),
                                       int onAirSize = sizeof(ShotOnAir));

/**
 * The director commands of a shot, in their order. A fixed shot after a fixed
 * shot is preceded by a chase shot on modeResetTarget, which the HLTV client
 * never shows, so that it switches into fixed mode and takes the new angles
 * and field of view.
 *
 * @param rigCamera     A rig shot's camera entity, -1 without.
 * @param rigLook       A rig shot's look entity, -1 without.
 * @return              How many of first and second it filled, 0 when the
 *                      shot cannot be broadcast (a rig without its entities).
 * @error               A shot kind that is no ShotKind, a position, angle or
 *                      fov that is not finite, or a duration that is negative
 *                      or not finite.
 */
native int TF2Director_ShotBroadcasts(const any[] shot, bool afterFixedShot, int modeResetTarget, int rigCamera,
                                      int rigLook, any[] first, any[] second, int shotSize = sizeof(Shot),
                                      int broadcastSize = sizeof(Broadcast));

// ---------------------------------------------------------------------- log

/**
 * Opens the timeline log next to the demo (its path without .dem, with
 * .timeline.jsonl, relative to the game folder) and writes its recording
 * line. A log already open is closed first, without telling whether it was
 * written whole: close it with TF2Director_CloseLog to learn that.
 *
 * @return              False if it cannot be opened.
 * @error               A tick outside 0 to 2^30, a delay outside 0 to 120, a
 *                      tick interval outside 0.001 to 0.1, or a demo or map
 *                      name with a quote, a backslash or a control character.
 */
native bool TF2Director_OpenLog(const char[] demoFilename, int tick, float delay, float tickInterval,
                                const char[] map);

/**
 * Closes the timeline log, if one is open.
 *
 * @return              False when the log opened last was not written whole
 *                      (a full disk): lines or its end are missing. True when
 *                      it was, or no log was opened since TF2Director_Reset.
 */
native bool TF2Director_CloseLog();

native bool TF2Director_IsLogOpen();

// ------------------------------------------------------------------- replay

/**
 * Replays a timeline log with a director of its own, on this map's cameras
 * and control points and the live director's settings: reads the log,
 * steps the rigs over its samples and runs the policy at the director's
 * cadence, the rig and shot lines into the output log. The live director is
 * not touched.
 *
 * Runs at once, on the server's main thread: the server stands still until
 * the replay is done, for a time in proportion to the log's length (a 20
 * minute match takes 1 to 2 seconds with the host tool's BSP traces; the
 * engine's traces may be slower), up to the day of ticks below. Replay only
 * while nobody plays or watches.
 *
 * The log's tick interval is taken unless it is the %.6f truncation of the
 * live director's own; a line whose tick lies outside 0 to 2^30 is skipped,
 * a recording's tick_interval outside 0.001 to 0.1 or delay outside 0 to 300
 * is not taken, a player sample's origin with a coordinate beyond 65536
 * units is taken as 0,0,0, its team and class out of range as none, and an
 * objective sample's points and teams out of range are mapped to none. A
 * log whose ticks span more than a day is not replayed
 * (DirectorReplay_TooLong); run then holds what was read. An output log
 * that could not be written whole (a full disk) gives
 * DirectorReplay_CannotWrite after the replay, run holding all of it.
 *
 * @param timeline      The timeline log, relative to the game folder.
 * @param output        The output log, relative to the game folder.
 * @param serverTick    The server tick the shot lines give.
 * @param run           What the replay read and did.
 * @error               A server tick outside 0 to 2^30.
 */
native DirectorReplayResult TF2Director_Replay(const char[] timeline, const char[] output, int serverTick, any[] run,
                                               int size = sizeof(DirectorReplay));

public Extension __ext_tf2director = {
	name = "tf2director",
	file = "tf2director.ext",
#if defined AUTOLOAD_EXTENSIONS
	autoload = 1,
#else
	autoload = 0,
#endif
#if defined REQUIRE_EXTENSIONS
	required = 1,
#else
	required = 0,
#endif
};

#if !defined REQUIRE_EXTENSIONS
public void __ext_tf2director_SetNTVOptional() {
	MarkNativeAsOptional("TF2Director_Reset");
	MarkNativeAsOptional("TF2Director_SetSettings");
	MarkNativeAsOptional("TF2Director_SetBroadcastDelay");
	MarkNativeAsOptional("TF2Director_AddCamera");
	MarkNativeAsOptional("TF2Director_CameraCount");
	MarkNativeAsOptional("TF2Director_GetCamera");
	MarkNativeAsOptional("TF2Director_ClearControlPoints");
	MarkNativeAsOptional("TF2Director_AddControlPoint");
	MarkNativeAsOptional("TF2Director_ControlPointCount");
	MarkNativeAsOptional("TF2Director_FindCameraForPoint");
	MarkNativeAsOptional("TF2Director_AddFact");
	MarkNativeAsOptional("TF2Director_FactCount");
	MarkNativeAsOptional("TF2Director_FirstFactAtOrAfter");
	MarkNativeAsOptional("TF2Director_AddSample");
	MarkNativeAsOptional("TF2Director_AddObjective");
	MarkNativeAsOptional("TF2Director_GetObjectiveAt");
	MarkNativeAsOptional("TF2Director_PruneHistory");
	MarkNativeAsOptional("TF2Director_SetRigSubject");
	MarkNativeAsOptional("TF2Director_StepRigs");
	MarkNativeAsOptional("TF2Director_GetRigPose");
	MarkNativeAsOptional("TF2Director_RigClearChoices");
	MarkNativeAsOptional("TF2Director_Decide");
	MarkNativeAsOptional("TF2Director_StartShot");
	MarkNativeAsOptional("TF2Director_ForgetCurrentShot");
	MarkNativeAsOptional("TF2Director_FinishStep");
	MarkNativeAsOptional("TF2Director_GetPlannedShot");
	MarkNativeAsOptional("TF2Director_GetPlannedPose");
	MarkNativeAsOptional("TF2Director_GetStepTimes");
	MarkNativeAsOptional("TF2Director_GetCurrentShot");
	MarkNativeAsOptional("TF2Director_ShotBroadcasts");
	MarkNativeAsOptional("TF2Director_OpenLog");
	MarkNativeAsOptional("TF2Director_CloseLog");
	MarkNativeAsOptional("TF2Director_IsLogOpen");
	MarkNativeAsOptional("TF2Director_Replay");
}
#endif
