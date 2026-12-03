/**
 * Copyright 2026 ETF2L Contributors, Dave
 *
 * The helpers of the natives' tests (test_boundary.sp,
 * test_map_and_stores.sp, test_director.sp): the includes, the director's
 * test values and the stocks that build and check them.
 */

#if defined _tf2director_tests_included
#endinput
#endif
#define _tf2director_tests_included

#include <sourcemod>
// TFClass_Medic for the samples; the runner has no tf2 extension.
#undef REQUIRE_EXTENSIONS
#include <tf2>
#define REQUIRE_EXTENSIONS
#include <tf2director>
#include <smrunner>

#define TICK_INTERVAL 0.015
#define MAX_LOG_TICK (1 << 30)
#define LOG_LINE_LENGTH 512

/** NaN, which SourcePawn has no literal for. */
stock float NotANumber() {
	return view_as<float>(0x7FC00000);
}

stock void ResetDirector() {
	TF2Director_Reset("cp_test", TICK_INTERVAL);
}

/** Runs failing, which must end in one plugin error containing text. */
stock void ExpectNativeError(Function failing, const char[] text) {
	Runner.ExpectError(text);
	Call_StartFunction(null, failing);
	Call_Finish();
}

/** Runs a public function of another plugin under test. */
stock void CallPlugin(const char[] file, const char[] name) {
	Handle plugin = FindPluginByFile(file);
	Assert.True(plugin != null, "%s is loaded", file);
	Function target = GetFunctionByName(plugin, name);
	Assert.True(target != INVALID_FUNCTION, "%s has %s", file, name);
	Call_StartFunction(plugin, target);
	Call_Finish();
}

/** Reads the lines of a file below the game folder, without their newlines. */
stock int ReadLines(const char[] path, char[][] lines, int maxLines) {
	File file = OpenFile(path, "r");
	Assert.True(file != null, "%s can be read", path);
	int count = 0;
	while (count < maxLines && file.ReadLine(lines[count], LOG_LINE_LENGTH)) {
		TrimString(lines[count]);
		count++;
	}
	delete file;
	return count;
}

stock void SetVector3(float vector[3], float x, float y, float z) {
	vector[0] = x;
	vector[1] = y;
	vector[2] = z;
}

stock void AssertVector3(const float actual[3], float x, float y, float z, const char[] what) {
	Assert.FloatEqual(actual[0], x, 0.0001, "%s x", what);
	Assert.FloatEqual(actual[1], y, 0.0001, "%s y", what);
	Assert.FloatEqual(actual[2], z, 0.0001, "%s z", what);
}

stock void MakeSample(int tick, PlayerSample sample) {
	sample.tick = tick;
	SetVector3(sample.origin, 101.0, 202.0, 303.0);
	sample.health = 150;
	sample.team = 2;
	sample.class = TFClass_Medic;
	sample.alive = true;
	sample.healers = 1;
	sample.uberCharge = 0.25;
	sample.angles[0] = 12.5;
	sample.angles[1] = -45.5;
	sample.onGround = true;
}

stock void MakeObjective(int tick, ObjectiveSample sample) {
	sample.tick = tick;
	sample.contestedPoint = 1;
	sample.frontlinePoint = 2;
	sample.roundActive = true;
	int owners[MAX_CONTROL_POINTS] = {2, 2, 0, 3, 3, 0, 0, 0};
	int capping[MAX_CONTROL_POINTS] = {0, 3, 0, 0, 0, 0, 0, 0};
	for (int index = 0; index < MAX_CONTROL_POINTS; index++) {
		sample.owners[index] = owners[index];
		sample.cappingTeams[index] = capping[index];
	}
}

stock void MakeCamera(MapCamera camera, int entity, float x, float y, float z, float yaw, int point) {
	camera.entity = entity;
	SetVector3(camera.origin, x, y, z);
	SetVector3(camera.angles, 0.0, yaw, 0.0);
	camera.fov = 90.0;
	camera.point = point;
	camera.welcome = false;
}

stock void MakeFixedShot(Shot shot) {
	shot.kind = ShotKind_Fixed;
	shot.target = 7;
	shot.target2 = 0;
	SetVector3(shot.position, 1.0, 2.0, 3.0);
	SetVector3(shot.angles, 10.0, 20.0, 0.0);
	shot.fov = 75.0;
	shot.rig = NO_RIG;
	shot.duration = 6.0;
	strcopy(shot.reason, sizeof(shot.reason), "test");
}

/** TF2Director_CameraCount as a function to run in ExpectNativeError. */
stock int CallCameraCount() {
	return TF2Director_CameraCount();
}
