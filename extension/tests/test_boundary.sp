/**
 * Copyright 2026 ETF2L Contributors, Dave
 *
 * The tests of what the natives refuse before they look at a value, run
 * with smrunner (sm-runner) against the natives' test build of the
 * extension (the game server's SourceMod layer, its traces through an open
 * world):
 *
 *     smrunner test test_boundary.smx test_map_and_stores.smx test_director.smx \
 *         --extensions <test build> \
 *         --plugin tf2director_skewed.smx --plugin tf2director_driver.smx
 *
 * An argument count of another include, an address outside the plugin's
 * memory and an enum struct of another size are native errors; the director
 * needs a reset and goes with the plugin that drives it.
 */
#pragma semicolon 1
#pragma newdecls required

#include <tf2director_tests>

/* ------------------------------------------------------ the argument count */

public void Test_AnOlderIncludesArgumentCountIsANativeError() {
	ResetDirector();
	Runner.ExpectError("TF2Director_AddFact takes 8 arguments, the plugin passed 7");
	CallPlugin("tf2director_skewed.smx", "Skewed_AddFactWithSevenArguments");
	Assert.Equal(TF2Director_FactCount(), 0, "nothing was added");
}

public void Test_ANewerIncludesArgumentCountIsANativeError() {
	Runner.ExpectError("TF2Director_Reset takes 2 arguments, the plugin passed 3");
	CallPlugin("tf2director_skewed.smx", "Skewed_ResetWithThreeArguments");
	ExpectNativeError(CallCameraCount, "no director yet");
}

/* ---------------------------------------------------------------- addresses */

public void Test_AnArrayOutsideThePluginsMemoryIsANativeError() {
	ResetDirector();
	Runner.ExpectError("an array argument is not in the plugin's memory");
	CallPlugin("tf2director_skewed.smx", "Skewed_AddControlPointAtAnInvalidAddress");
	Runner.ExpectError("an array argument is not in the plugin's memory");
	CallPlugin("tf2director_skewed.smx", "Skewed_AddControlPointAtANegativeAddress");
	Assert.Equal(TF2Director_ControlPointCount(), 0, "nothing was added");
}

public void Test_AStringOutsideThePluginsMemoryIsANativeError() {
	ResetDirector();
	Runner.ExpectError("a string argument is not in the plugin's memory");
	CallPlugin("tf2director_skewed.smx", "Skewed_OpenLogWithAnInvalidString");
	Assert.False(TF2Director_IsLogOpen());
}

// The newest heap allocation ends where the gap between heap and stack
// begins: a one cell array passed as a MapCamera starts inside the plugin's
// memory and ends outside it.
void AddCameraRunningPastTheHeap() {
	int[] tail = new int[1];
	TF2Director_AddCamera(tail, sizeof(MapCamera));
}

public void Test_AnArrayRunningPastThePluginsMemoryIsANativeError() {
	ResetDirector();
	ExpectNativeError(AddCameraRunningPastTheHeap, "an array argument of 10 cells runs past the plugin's memory");
	Assert.Equal(TF2Director_CameraCount(), 0, "nothing was added");
}

/* --------------------------------------------------------- the enum structs */

void AddCameraOfNineCells() {
	MapCamera camera;
	TF2Director_AddCamera(camera, sizeof(MapCamera) - 1);
}

void GetObjectiveOfTwentyOneCells() {
	ObjectiveSample sample;
	TF2Director_GetObjectiveAt(0, sample, sizeof(ObjectiveSample) + 1);
}

void ReplayIntoASmallerRun() {
	DirectorReplay run;
	TF2Director_Replay("missing.jsonl", "missing.out.jsonl", 0, run, sizeof(DirectorReplay) - 1);
}

public void Test_AnEnumStructOfAnotherSizeIsANativeError() {
	ResetDirector();
	ExpectNativeError(AddCameraOfNineCells, "MapCamera has 9 cells, tf2director expects 10");
	ExpectNativeError(GetObjectiveOfTwentyOneCells, "ObjectiveSample has 21 cells, tf2director expects 20");
	ExpectNativeError(ReplayIntoASmallerRun, "DirectorReplay has 22 cells, tf2director expects 23");
}

public void Test_TheEnumStructsHaveTheExtensionsSizes() {
	Assert.Equal(sizeof(PlayerSample), 13);
	Assert.Equal(sizeof(ObjectiveSample), 20);
	Assert.Equal(sizeof(MapCamera), 10);
	Assert.Equal(sizeof(Shot), 20);
	Assert.Equal(sizeof(ShotOnAir), 5);
	Assert.Equal(sizeof(Broadcast), 15);
	Assert.Equal(sizeof(DirectorReplay), 23);
}

/* ---------------------------------------------------------- the director */

// Every native but TF2Director_Reset, with good arguments, as a function to
// run in ExpectNativeError.
void CallSetSettings() {
	TF2Director_SetSettings(2.0, 4.0, 10.0, true, 700.0, 4, true, 4.0);
}

void CallSetBroadcastDelay() {
	TF2Director_SetBroadcastDelay(90.0);
}

void CallAddCamera() {
	MapCamera camera;
	MakeCamera(camera, 1, 0.0, 0.0, 0.0, 0.0, NO_POINT);
	TF2Director_AddCamera(camera);
}

void CallGetCamera() {
	MapCamera camera;
	TF2Director_GetCamera(0, camera);
}

void CallClearControlPoints() {
	TF2Director_ClearControlPoints();
}

void CallAddControlPoint() {
	float position[3];
	TF2Director_AddControlPoint(position);
}

void CallControlPointCount() {
	TF2Director_ControlPointCount();
}

void CallFindCameraForPoint() {
	TF2Director_FindCameraForPoint(0);
}

void CallAddFact() {
	TF2Director_AddFact(10, FactKind_RoundStart, 0, 0, 0, NO_POINT, 0);
}

void CallFactCount() {
	TF2Director_FactCount();
}

void CallFirstFactAtOrAfter() {
	TF2Director_FirstFactAtOrAfter(0);
}

void CallAddSample() {
	PlayerSample sample;
	MakeSample(10, sample);
	TF2Director_AddSample(1, sample);
}

void CallAddObjective() {
	ObjectiveSample sample;
	MakeObjective(10, sample);
	TF2Director_AddObjective(sample);
}

void CallGetObjectiveAt() {
	ObjectiveSample sample;
	TF2Director_GetObjectiveAt(10, sample);
}

void CallPruneHistory() {
	TF2Director_PruneHistory(10);
}

void CallSetRigSubject() {
	float eye[3];
	float angles[2];
	TF2Director_SetRigSubject(1, true, true, eye, angles);
}

void CallStepRigs() {
	TF2Director_StepRigs(10, TICK_INTERVAL);
}

void CallGetRigPose() {
	float origin[3];
	float look[3];
	bool jumped;
	TF2Director_GetRigPose(RIG_WIDE, origin, look, jumped);
}

void CallRigClearChoices() {
	float look[3];
	int firstClear;
	TF2Director_RigClearChoices(look, 300.0, firstClear);
}

void CallDecide() {
	Shot shot;
	TF2Director_Decide(10, shot);
}

void CallStartShot() {
	TF2Director_StartShot(10);
}

void CallForgetCurrentShot() {
	TF2Director_ForgetCurrentShot();
}

void CallFinishStep() {
	TF2Director_FinishStep(10);
}

void CallGetPlannedShot() {
	int rig;
	int pair;
	int sceneStartTick;
	TF2Director_GetPlannedShot(rig, pair, sceneStartTick);
}

void CallGetPlannedPose() {
	float origin[3];
	float look[3];
	TF2Director_GetPlannedPose(10, origin, look);
}

void CallGetStepTimes() {
	float median;
	float p99;
	float max;
	TF2Director_GetStepTimes(median, p99, max);
}

void CallGetCurrentShot() {
	Shot shot;
	ShotOnAir onAir;
	TF2Director_GetCurrentShot(shot, onAir);
}

void CallShotBroadcasts() {
	Shot shot;
	MakeFixedShot(shot);
	Broadcast first;
	Broadcast second;
	TF2Director_ShotBroadcasts(shot, false, -1, -1, -1, first, second);
}

void CallOpenLog() {
	TF2Director_OpenLog("director-test.dem", 0, 0.0, TICK_INTERVAL, "cp_test");
}

void CallCloseLog() {
	TF2Director_CloseLog();
}

void CallReplay() {
	DirectorReplay run;
	TF2Director_Replay("missing.jsonl", "missing.out.jsonl", 0, run);
}

public void Test_EveryNativeButResetNeedsADirector() {
	char noDirector[] = "no director yet: call TF2Director_Reset at the map's start";
	ExpectNativeError(CallSetSettings, noDirector);
	ExpectNativeError(CallSetBroadcastDelay, noDirector);
	ExpectNativeError(CallAddCamera, noDirector);
	ExpectNativeError(CallCameraCount, noDirector);
	ExpectNativeError(CallGetCamera, noDirector);
	ExpectNativeError(CallClearControlPoints, noDirector);
	ExpectNativeError(CallAddControlPoint, noDirector);
	ExpectNativeError(CallControlPointCount, noDirector);
	ExpectNativeError(CallFindCameraForPoint, noDirector);
	ExpectNativeError(CallAddFact, noDirector);
	ExpectNativeError(CallFactCount, noDirector);
	ExpectNativeError(CallFirstFactAtOrAfter, noDirector);
	ExpectNativeError(CallAddSample, noDirector);
	ExpectNativeError(CallAddObjective, noDirector);
	ExpectNativeError(CallGetObjectiveAt, noDirector);
	ExpectNativeError(CallPruneHistory, noDirector);
	ExpectNativeError(CallSetRigSubject, noDirector);
	ExpectNativeError(CallStepRigs, noDirector);
	ExpectNativeError(CallGetRigPose, noDirector);
	ExpectNativeError(CallRigClearChoices, noDirector);
	ExpectNativeError(CallDecide, noDirector);
	ExpectNativeError(CallStartShot, noDirector);
	ExpectNativeError(CallForgetCurrentShot, noDirector);
	ExpectNativeError(CallFinishStep, noDirector);
	ExpectNativeError(CallGetPlannedShot, noDirector);
	ExpectNativeError(CallGetPlannedPose, noDirector);
	ExpectNativeError(CallGetStepTimes, noDirector);
	ExpectNativeError(CallGetCurrentShot, noDirector);
	ExpectNativeError(CallShotBroadcasts, noDirector);
	ExpectNativeError(CallOpenLog, noDirector);
	ExpectNativeError(CallCloseLog, noDirector);
	ExpectNativeError(CallIsLogOpen, noDirector);
	ExpectNativeError(CallReplay, noDirector);
	ResetDirector();
	Assert.Equal(TF2Director_CameraCount(), 0);
	Assert.Equal(TF2Director_ControlPointCount(), 0);
	Assert.Equal(TF2Director_FactCount(), 0);
	Assert.False(TF2Director_IsLogOpen());
}

/* ---------------------------------------------------- the driving plugin */

bool CallIsLogOpen() {
	return TF2Director_IsLogOpen();
}

public void Test_TheDirectorGoesWithThePluginThatDrivesIt() {
	CallPlugin("tf2director_driver.smx", "Driver_ResetAndOpenLog");
	Assert.True(TF2Director_IsLogOpen());
	Assert.Equal(TF2Director_FactCount(), 1);

	Runner.Command("sm plugins unload tf2director_driver");
	Runner.Frames(1);
	Assert.True(FindPluginByFile("tf2director_driver.smx") == null, "the driver is unloaded");
	ExpectNativeError(CallIsLogOpen, "no director yet");

	char lines[4][LOG_LINE_LENGTH];
	Assert.Equal(ReadLines("driver-test.timeline.jsonl", lines, sizeof(lines)), 2, "the log was closed whole");
	Assert.StrContains(lines[1], "\"kind\":\"round_start\"");
}

public void Test_AnotherPluginsUnloadKeepsTheDirector() {
	CallPlugin("tf2director_driver.smx", "Driver_ResetAndOpenLog");
	ResetDirector();
	Assert.True(TF2Director_OpenLog("director-test.dem", 0, 0.0, TICK_INTERVAL, "cp_test"));

	Runner.Command("sm plugins unload tf2director_driver");
	Runner.Frames(1);
	Assert.True(FindPluginByFile("tf2director_driver.smx") == null, "the driver is unloaded");
	Assert.True(TF2Director_IsLogOpen(), "the test plugin drives the director now");
	TF2Director_CloseLog();
}
