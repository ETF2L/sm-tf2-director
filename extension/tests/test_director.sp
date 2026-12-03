/**
 * Copyright 2026 ETF2L Contributors, Dave
 *
 * The tests of the rigs', the director's, the log's and the replay's natives
 * with good arguments and with each value out of range, run with smrunner
 * (sm-runner) against the natives' test build of the extension (see
 * test_boundary.sp): a rig's pose, a decided shot on air, a shot's
 * broadcasts and a short replay check their enum structs field by field.
 */
#pragma semicolon 1
#pragma newdecls required

#include <tf2director_tests>

/* --------------------------------------------------------------------- rigs */

float g_StepSeconds;

void StepTheRigs() {
	TF2Director_StepRigs(100, g_StepSeconds);
}

void GetThePoseOfRigCount() {
	float origin[3];
	float look[3];
	bool jumped;
	TF2Director_GetRigPose(RIG_COUNT, origin, look, jumped);
}

void SetASubjectOfClientZero() {
	float eye[3];
	float angles[2];
	TF2Director_SetRigSubject(0, true, true, eye, angles);
}

void SetASubjectWithAnInfiniteEye() {
	float eye[3];
	eye[0] = view_as<float>(0x7F800000);
	float angles[2];
	TF2Director_SetRigSubject(1, true, true, eye, angles);
}

void ChooseAtANegativeDistance() {
	float look[3];
	int firstClear;
	TF2Director_RigClearChoices(look, -1.0, firstClear);
}

public void Test_TheRigsStepAndTellTheirPoses() {
	ResetDirector();
	float eye[3];
	SetVector3(eye, 100.0, 200.0, 64.0);
	float angles[2] = {0.0, 90.0};
	TF2Director_SetRigSubject(1, true, true, eye, angles);
	g_StepSeconds = TICK_INTERVAL;
	StepTheRigs();

	float origin[3];
	float look[3];
	bool jumped = true;
	Assert.False(TF2Director_GetRigPose(RIG_WIDE, origin, look, jumped), "no rig runs without a shot");

	// Client 1's follow rig starts with a jump, looks ahead of its subject's
	// eye along the yaw of 90 degrees, and moves on without one.
	jumped = false;
	Assert.True(TF2Director_GetRigPose(1, origin, look, jumped), "the subject's follow rig runs");
	Assert.True(jumped, "a starting rig jumps");
	Assert.FloatEqual(look[0], 100.0, 0.01, "look x");
	Assert.True(look[1] > 200.0, "the rig looks along the subject's yaw");
	Assert.FloatEqual(look[2], 64.0, 0.01, "look z");
	TF2Director_SetRigSubject(1, true, true, eye, angles);
	TF2Director_StepRigs(101, TICK_INTERVAL);
	Assert.True(TF2Director_GetRigPose(1, origin, look, jumped));
	Assert.False(jumped, "a running rig moves on without a jump");

	ExpectNativeError(GetThePoseOfRigCount, "rig 103 is out of range");

	float lookAt[3];
	int firstClear = -2;
	int clear = TF2Director_RigClearChoices(lookAt, 500.0, firstClear);
	Assert.True(clear > 0, "an open world is clear all around");
	Assert.Equal(firstClear, 0);

	g_StepSeconds = -0.015;
	ExpectNativeError(StepTheRigs, "the rig step's seconds must be a finite number of 0 or more, not -0.015");
	g_StepSeconds = NotANumber();
	ExpectNativeError(StepTheRigs, "the rig step's seconds must be a finite number of 0 or more, not nan");
	ExpectNativeError(SetASubjectOfClientZero, "client 0 is out of range");
	ExpectNativeError(SetASubjectWithAnInfiniteEye, "the rig subject's eye must be finite, not inf 0 0");
	ExpectNativeError(ChooseAtANegativeDistance, "the distance must be a finite number of 0 or more, not -1");
}

/* ----------------------------------------------------------------- director */

void StartAShotThatWasNotDecided() {
	TF2Director_StartShot(100);
}

void DecideBeforeTickZero() {
	Shot shot;
	TF2Director_Decide(-1, shot);
}

public void Test_ADecidedShotGoesOnAirAndIsForgotten() {
	ResetDirector();
	MapCamera camera;
	MakeCamera(camera, 5, 600.0, 0.0, 64.0, 180.0, NO_POINT);
	camera.welcome = true;
	TF2Director_AddCamera(camera);
	ExpectNativeError(StartAShotThatWasNotDecided, "no decided shot waits");
	AddAShortMatch();

	Shot shot;
	DirectorDecision decision = TF2Director_Decide(400, shot);
	Assert.Equal(decision, DirectorDecision_Cut, "the first step cuts to a shot");
	TF2Director_StartShot(1500);

	Shot onAirShot;
	ShotOnAir onAir;
	Assert.True(TF2Director_GetCurrentShot(onAirShot, onAir));
	Assert.Equal(onAirShot.kind, shot.kind);
	Assert.Equal(onAirShot.target, shot.target);
	AssertVector3(onAirShot.position, shot.position[0], shot.position[1], shot.position[2], "position");
	AssertVector3(onAirShot.angles, shot.angles[0], shot.angles[1], shot.angles[2], "angles");
	Assert.FloatEqual(onAirShot.duration, shot.duration);
	Assert.StrEqual(onAirShot.reason, shot.reason);
	Assert.Equal(onAir.startTick, 400, "the shot starts at its broadcast tick");
	Assert.True(onAir.endTick > onAir.startTick, "and ends after it");

	TF2Director_ForgetCurrentShot();
	Assert.False(TF2Director_GetCurrentShot(onAirShot, onAir));
	ExpectNativeError(DecideBeforeTickZero, "the broadcast tick must be 0 to 1073741824, not -1");
}

void FinishAStepBeforeTickZero() {
	TF2Director_FinishStep(-1);
}

void GetAPlannedPoseBeforeTickZero() {
	float origin[3];
	float look[3];
	TF2Director_GetPlannedPose(-1, origin, look);
}

// Directs the short match from broadcast tick 400 to 640 with the settings'
// planned rigs on or off: every step decides, puts a cut on air and ends.
// Returns how many steps had a planned shot on air, each checked.
int DirectTheShortMatch(bool plannedRigs) {
	ResetDirector();
	TF2Director_SetSettings(2.0, 4.0, 10.0, true, 700.0, 4, plannedRigs, 4.0);
	AddAShortMatch();
	int plannedSteps = 0;
	for (int tick = 400; tick <= 640; tick += 17) {
		Shot shot;
		if (TF2Director_Decide(tick, shot) != DirectorDecision_Keep) {
			TF2Director_StartShot(tick + 1000);
		}
		TF2Director_FinishStep(tick);

		int rig;
		int pair;
		int sceneStartTick;
		if (!TF2Director_GetPlannedShot(rig, pair, sceneStartTick)) {
			continue;
		}
		plannedSteps++;
		Assert.True(rig >= PLANNED_RIG_FIRST && rig < PLANNED_RIG_FIRST + PLANNED_RIG_TYPES, "a planned rig");
		Assert.True(pair == 0 || pair == 1, "one of its two pairs");
		Assert.True(sceneStartTick >= 400 && sceneStartTick <= tick, "its scene went on air at a step");
		float origin[3];
		float look[3];
		Assert.True(TF2Director_GetPlannedPose(tick + 10, origin, look), "the planned shot has a pose ahead");
	}
	return plannedSteps;
}

public void Test_PlannedShotsGiveTheirPosesAndStepsAreTimed() {
	Assert.Equal(DirectTheShortMatch(false), 0, "without planned rigs no planned shot goes on air");
	float origin[3];
	float look[3];
	Assert.False(TF2Director_GetPlannedPose(500, origin, look), "and no planned pose is there");
	float median;
	float p99;
	float max;
	Assert.Equal(TF2Director_GetStepTimes(median, p99, max), 15, "every step is timed");
	Assert.True(median >= 0.0 && p99 >= median && max >= p99, "the times are ordered");

	DirectTheShortMatch(true);
	TF2Director_ForgetCurrentShot();
	int rig;
	int pair;
	int sceneStartTick;
	Assert.False(TF2Director_GetPlannedShot(rig, pair, sceneStartTick), "a forgotten shot is no planned shot");
	ResetDirector();
	median = -1.0;
	p99 = -1.0;
	max = -1.0;
	Assert.Equal(TF2Director_GetStepTimes(median, p99, max), 0, "a new director has no steps");
	Assert.True(median == -1.0 && p99 == -1.0 && max == -1.0, "and leaves the times unchanged");
	ExpectNativeError(FinishAStepBeforeTickZero, "the broadcast tick must be 0 to 1073741824, not -1");
	ExpectNativeError(GetAPlannedPoseBeforeTickZero, "the pose's tick must be 0 to 1073741824, not -1");
}

Shot g_Shot;

int BroadcastTheShot() {
	Broadcast first;
	Broadcast second;
	return TF2Director_ShotBroadcasts(g_Shot, false, -1, -1, -1, first, second);
}

void BroadcastIntoASmallerBroadcast() {
	Broadcast first;
	Broadcast second;
	TF2Director_ShotBroadcasts(g_Shot, false, -1, -1, -1, first, second, sizeof(Shot), sizeof(Broadcast) - 1);
}

public void Test_AShotsBroadcastsCarryItsFields() {
	ResetDirector();
	Shot shot;
	MakeFixedShot(shot);
	Broadcast first;
	Broadcast second;
	Assert.Equal(TF2Director_ShotBroadcasts(shot, false, -1, -1, -1, first, second), 1);
	Assert.True(first.isFixed);
	AssertVector3(first.position, 1.0, 2.0, 3.0, "position");
	AssertVector3(first.angles, 10.0, 20.0, 0.0, "angles");
	Assert.FloatEqual(first.fov, 75.0);
	Assert.Equal(first.target, 7);

	Assert.Equal(TF2Director_ShotBroadcasts(shot, true, 9, -1, -1, first, second), 2, "a mode reset comes first");
	Assert.False(first.isFixed);
	Assert.Equal(first.target1, 9);
	Assert.Equal(first.target2, 0);
	Assert.Equal(first.distance, 96);
	Assert.Equal(first.phi, 20);
	Assert.Equal(first.theta, 0);
	Assert.False(first.inEye);
	Assert.True(second.isFixed);
	Assert.Equal(second.target, 7);

	shot.kind = ShotKind_FirstPerson;
	shot.target = 3;
	shot.target2 = 4;
	Assert.Equal(TF2Director_ShotBroadcasts(shot, false, -1, -1, -1, first, second), 1);
	Assert.False(first.isFixed);
	Assert.Equal(first.target1, 3);
	Assert.Equal(first.target2, 4);
	Assert.Equal(first.distance, 0);
	Assert.True(first.inEye);

	shot.kind = ShotKind_Rig;
	Assert.Equal(TF2Director_ShotBroadcasts(shot, false, -1, -1, -1, first, second), 0, "a rig needs its entities");
	Assert.Equal(TF2Director_ShotBroadcasts(shot, false, -1, 50, 51, first, second), 1);
	Assert.Equal(first.target1, 50);
	Assert.Equal(first.target2, 51);

	MakeFixedShot(g_Shot);
	g_Shot.kind = view_as<ShotKind>(4);
	ExpectNativeError(BroadcastTheShot, "shot kind 4 is unknown");
	MakeFixedShot(g_Shot);
	g_Shot.duration = -1.0;
	ExpectNativeError(BroadcastTheShot, "the Shot's duration must be a finite number of 0 or more, not -1");
	MakeFixedShot(g_Shot);
	g_Shot.angles[0] = NotANumber();
	ExpectNativeError(BroadcastTheShot, "the Shot's angles must be finite, not nan 20 0");
	MakeFixedShot(g_Shot);
	ExpectNativeError(BroadcastIntoASmallerBroadcast, "Broadcast has 14 cells, tf2director expects 15");
}

/* ---------------------------------------------------------------------- log */

int g_LogTick;
float g_LogDelay;
float g_LogTickInterval;

void OpenTheLog() {
	TF2Director_OpenLog("director-test.dem", g_LogTick, g_LogDelay, g_LogTickInterval, "cp_test");
}

void OpenALogWithABackslash() {
	TF2Director_OpenLog("demos\\director-test.dem", 0, 0.0, TICK_INTERVAL, "cp_test");
}

public void Test_TheLogsRecordingLineIsChecked() {
	ResetDirector();
	Assert.True(TF2Director_CloseLog(), "no log was opened since the reset, none was cut short");
	g_LogTick = 0;
	g_LogDelay = 120.0;
	g_LogTickInterval = TICK_INTERVAL;
	OpenTheLog();
	Assert.True(TF2Director_IsLogOpen());
	TF2Director_CloseLog();

	g_LogTick = -1;
	ExpectNativeError(OpenTheLog, "the recording's tick must be 0 to 1073741824, not -1");
	g_LogTick = 0;
	g_LogDelay = 121.0;
	ExpectNativeError(OpenTheLog, "the broadcast delay must be 0 to 120, not 121");
	g_LogDelay = 0.0;
	g_LogTickInterval = 0.0;
	ExpectNativeError(OpenTheLog, "the tick interval must be 0.001 to 0.1, not 0");
	ExpectNativeError(OpenALogWithABackslash,
	                  "the demo's file name must not hold quotes, backslashes or control characters");
	Assert.False(TF2Director_IsLogOpen(), "no log was opened");
}

/* ------------------------------------------------------------------- replay */

// A short match: a round start, a kill, the samples of two players every
// half second and an objective sample with them.
void AddAShortMatch() {
	TF2Director_AddFact(10, FactKind_RoundStart, 0, 0, 0, NO_POINT, 0);
	for (int tick = 33; tick <= 660; tick += 33) {
		for (int client = 1; client <= 2; client++) {
			PlayerSample sample;
			MakeSample(tick, sample);
			sample.team = client + 1;
			sample.origin[0] = float(client * 300 - 450);
			TF2Director_AddSample(client, sample);
		}
		ObjectiveSample objective;
		MakeObjective(tick, objective);
		TF2Director_AddObjective(objective);
	}
	TF2Director_AddFact(400, FactKind_Kill, 1, 2, 0, NO_POINT, 2);
}

// The short match into a timeline log, recorded from tick 5.
void RecordAShortMatch(const char[] demo) {
	Assert.True(TF2Director_OpenLog(demo, 5, 0.0, TICK_INTERVAL, "cp_test"));
	AddAShortMatch();
	TF2Director_CloseLog();
}

public void Test_AReplayReadsTheLogItIsGiven() {
	ResetDirector();
	RecordAShortMatch("director-replay.dem");

	DirectorReplay run;
	DirectorReplayResult result =
		TF2Director_Replay("director-replay.timeline.jsonl", "director-replay.out.jsonl", 5000, run);
	Assert.Equal(result, DirectorReplay_Done);
	Assert.Equal(run.firstTick, 5, "the recording line's tick");
	Assert.Equal(run.lastTick, 660);
	Assert.Equal(run.facts, 2);
	Assert.Equal(run.samples, 40);
	Assert.Equal(run.objectives, 20);
	Assert.True(run.cuts > 0, "the replay cut at least once");
	Assert.True(run.rigSamples > 0, "the replay stepped the rigs");
	Assert.StrEqual(run.map, "cp_test");
	Assert.True(FileExists("director-replay.out.jsonl"), "the replay wrote its output");
	Assert.Equal(TF2Director_FactCount(), 2, "the live director keeps its own facts");
	Shot shot;
	ShotOnAir onAir;
	Assert.False(TF2Director_GetCurrentShot(shot, onAir), "and has no shot on air");

	Assert.Equal(TF2Director_Replay("missing.jsonl", "missing.out.jsonl", 0, run), DirectorReplay_CannotRead);
	Assert.Equal(TF2Director_Replay("director-replay.timeline.jsonl", "no/such/folder/out.jsonl", 0, run),
	             DirectorReplay_CannotWrite);
}

public void Test_ALogSpanningMoreThanADayIsNotReplayed() {
	ResetDirector();
	Assert.True(TF2Director_OpenLog("director-long.dem", 100, 0.0, TICK_INTERVAL, "cp_test"));
	TF2Director_AddFact(100, FactKind_RoundStart, 0, 0, 0, NO_POINT, 0);
	TF2Director_AddFact(MAX_LOG_TICK, FactKind_RoundWin, 0, 0, 0, NO_POINT, 2);
	TF2Director_CloseLog();

	DirectorReplay run;
	Assert.Equal(TF2Director_Replay("director-long.timeline.jsonl", "director-long.out.jsonl", 0, run),
	             DirectorReplay_TooLong);
	Assert.Equal(run.facts, 2, "run holds what was read");
	Assert.False(FileExists("director-long.out.jsonl"), "nothing was written");
}
