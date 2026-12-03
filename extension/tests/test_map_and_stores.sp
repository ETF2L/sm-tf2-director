/**
 * Copyright 2026 ETF2L Contributors, Dave
 *
 * The tests of the map's, the settings' and the stores' natives with good
 * arguments and with each value out of range, run with smrunner (sm-runner)
 * against the natives' test build of the extension (see test_boundary.sp).
 * The enum structs are checked against the extension's cells field by field,
 * through round trips and the lines the timeline log writes.
 */
#pragma semicolon 1
#pragma newdecls required

#include <tf2director_tests>

/* ------------------------------------------------------------ map, settings */

float g_TickInterval;

void ResetAtTheTickInterval() {
	TF2Director_Reset("cp_test", g_TickInterval);
}

void ResetWithAQuoteInTheMapsName() {
	TF2Director_Reset("cp_\"test", TICK_INTERVAL);
}

public void Test_ResetTakesTheEnginesTickIntervals() {
	g_TickInterval = 0.001;
	ResetAtTheTickInterval();
	g_TickInterval = 0.1;
	ResetAtTheTickInterval();

	g_TickInterval = 0.0;
	ExpectNativeError(ResetAtTheTickInterval, "the tick interval must be 0.001 to 0.1, not 0");
	g_TickInterval = 0.2;
	ExpectNativeError(ResetAtTheTickInterval, "the tick interval must be 0.001 to 0.1, not 0.2");
	g_TickInterval = NotANumber();
	ExpectNativeError(ResetAtTheTickInterval, "the tick interval must be 0.001 to 0.1, not nan");
	ExpectNativeError(ResetWithAQuoteInTheMapsName, "the map's name must not hold quotes");
}

float g_LeadTime;
float g_MinShot;
float g_MaxShot;
float g_CaptureRadius;
int g_CapturePush;
float g_RigMaxFlight;

void SetTheSettings() {
	TF2Director_SetSettings(g_LeadTime, g_MinShot, g_MaxShot, true, g_CaptureRadius, g_CapturePush, true,
	                        g_RigMaxFlight);
}

void SetGoodSettings() {
	g_LeadTime = 2.0;
	g_MinShot = 4.0;
	g_MaxShot = 10.0;
	g_CaptureRadius = 700.0;
	g_CapturePush = 4;
	g_RigMaxFlight = 4.0;
}

public void Test_SettingsAreTakenInTheirRanges() {
	ResetDirector();
	SetGoodSettings();
	SetTheSettings();
	g_MinShot = 10.0;
	SetTheSettings();

	SetGoodSettings();
	g_MinShot = 12.0;
	ExpectNativeError(SetTheSettings,
	                  "the shortest shot (12 seconds) must not be longer than the longest (10 seconds)");
	SetGoodSettings();
	g_LeadTime = -1.0;
	ExpectNativeError(SetTheSettings, "the lead time must be 0 to 600, not -1");
	SetGoodSettings();
	g_MaxShot = 601.0;
	ExpectNativeError(SetTheSettings, "the longest shot must be 0 to 600, not 601");
	SetGoodSettings();
	g_MinShot = NotANumber();
	ExpectNativeError(SetTheSettings, "the shortest shot must be 0 to 600, not nan");
	SetGoodSettings();
	g_CaptureRadius = 70000.0;
	ExpectNativeError(SetTheSettings, "the capture radius must be 0 to 65536, not 70000");
	SetGoodSettings();
	g_CapturePush = MAXPLAYERS + 1;
	ExpectNativeError(SetTheSettings, "the capture push must be 0 to 101 players, not 102");
	SetGoodSettings();
	g_CapturePush = -1;
	ExpectNativeError(SetTheSettings, "the capture push must be 0 to 101 players, not -1");
	SetGoodSettings();
	g_RigMaxFlight = 0.0;
	ExpectNativeError(SetTheSettings, "the rig's longest flight must be 0.1 to 600, not 0");
	SetGoodSettings();
	g_RigMaxFlight = NotANumber();
	ExpectNativeError(SetTheSettings, "the rig's longest flight must be 0.1 to 600, not nan");
}

float g_Delay;

void SetTheBroadcastDelay() {
	TF2Director_SetBroadcastDelay(g_Delay);
}

public void Test_TheBroadcastDelayIsTvDelaysRange() {
	ResetDirector();
	g_Delay = 0.0;
	SetTheBroadcastDelay();
	g_Delay = 120.0;
	SetTheBroadcastDelay();

	g_Delay = 120.5;
	ExpectNativeError(SetTheBroadcastDelay, "the broadcast delay must be 0 to 120, not 120.5");
	g_Delay = -0.5;
	ExpectNativeError(SetTheBroadcastDelay, "the broadcast delay must be 0 to 120, not -0.5");
}

void AddCameraWithAnInfiniteFov() {
	MapCamera camera;
	MakeCamera(camera, 1, 0.0, 0.0, 0.0, 0.0, NO_POINT);
	camera.fov = view_as<float>(0x7F800000);
	TF2Director_AddCamera(camera);
}

public void Test_CamerasComeBackInTheirFields() {
	ResetDirector();
	MapCamera camera;
	MakeCamera(camera, 11, 1.5, 2.5, 3.5, 20.0, 2);
	camera.angles[0] = 10.0;
	camera.angles[2] = 30.0;
	camera.fov = 0.0;
	camera.welcome = true;
	TF2Director_AddCamera(camera);
	Assert.Equal(TF2Director_CameraCount(), 1);

	MapCamera back;
	Assert.True(TF2Director_GetCamera(0, back));
	Assert.Equal(back.entity, 11);
	AssertVector3(back.origin, 1.5, 2.5, 3.5, "origin");
	AssertVector3(back.angles, 10.0, 20.0, 30.0, "angles");
	Assert.FloatEqual(back.fov, 90.0, 0.0001, "a fov of 0 becomes 90");
	Assert.Equal(back.point, 2);
	Assert.True(back.welcome);
	Assert.False(TF2Director_GetCamera(1, back), "there is no second camera");

	ExpectNativeError(AddCameraWithAnInfiniteFov, "the MapCamera's fov must be a finite number, not inf");
	Assert.Equal(TF2Director_CameraCount(), 1, "the camera with the infinite fov was not added");
}

void AddANinthControlPoint() {
	float position[3];
	TF2Director_AddControlPoint(position);
}

void AddControlPointAtNaN() {
	float position[3];
	position[1] = NotANumber();
	TF2Director_AddControlPoint(position);
}

int FindCameraForPointOne() {
	return TF2Director_FindCameraForPoint(1);
}

public void Test_ControlPointsAreCountedFromZeroAndCapped() {
	ResetDirector();
	float position[3];
	for (int index = 0; index < MAX_CONTROL_POINTS; index++) {
		position[0] = float(index) * 100.0;
		Assert.Equal(TF2Director_AddControlPoint(position), index);
	}
	Assert.Equal(TF2Director_ControlPointCount(), MAX_CONTROL_POINTS);
	ExpectNativeError(AddANinthControlPoint, "a map has at most 8 control points");

	TF2Director_ClearControlPoints();
	Assert.Equal(TF2Director_ControlPointCount(), 0);
	ExpectNativeError(AddControlPointAtNaN, "the control point's position must be finite, not 0 nan 0");
}

// Point 0 lies at the origin; camera 0 stands west of it and looks west,
// away from it, camera 1 stands east of it and looks west, at it. Swapped
// origin and angles cells would see nothing.
public void Test_TheCameraFacingAPointSeesIt() {
	ResetDirector();
	MapCamera away;
	MakeCamera(away, 1, -600.0, 0.0, 64.0, 180.0, NO_POINT);
	TF2Director_AddCamera(away);
	MapCamera facing;
	MakeCamera(facing, 2, 600.0, 0.0, 64.0, 180.0, NO_POINT);
	TF2Director_AddCamera(facing);
	float position[3];
	TF2Director_AddControlPoint(position);

	Assert.Equal(TF2Director_FindCameraForPoint(0), 1);
	ExpectNativeError(FindCameraForPointOne, "control point 1 is not one of the director's 1");
}

/* ------------------------------------------------------------------- stores */

// The timeline log writes each value under its name: a cell out of its place
// shows as a value under another name.
public void Test_TheLogHoldsEveryValueUnderItsName() {
	ResetDirector();
	Assert.True(TF2Director_OpenLog("director-test.dem", 100, 90.0, TICK_INTERVAL, "cp_test"));
	Assert.True(TF2Director_IsLogOpen());
	TF2Director_AddFact(200, FactKind_Kill, 3, 4, 5, NO_POINT, 2, 17);
	PlayerSample sample;
	MakeSample(210, sample);
	TF2Director_AddSample(3, sample);
	ObjectiveSample objective;
	MakeObjective(220, objective);
	TF2Director_AddObjective(objective);
	Assert.True(TF2Director_CloseLog(), "the log was written whole");
	Assert.False(TF2Director_IsLogOpen());

	char lines[8][LOG_LINE_LENGTH];
	Assert.Equal(ReadLines("director-test.timeline.jsonl", lines, sizeof(lines)), 4);
	// The recording line's tick_interval is SourceMod's %.6f of 0.015, which
	// truncates: the plugin wrote the same.
	Assert.StrEqual(lines[0], "{\"type\":\"recording\",\"tick\":100,\"delay\":90.0,\"tick_interval\":0.014999," ...
	                "\"map\":\"cp_test\",\"file\":\"director-test.dem\"}");
	Assert.StrEqual(lines[1], "{\"type\":\"fact\",\"tick\":200,\"kind\":\"kill\",\"actor\":3,\"affected\":4," ...
	                "\"amount\":5,\"point\":-1,\"team\":2,\"custom\":17}");
	Assert.StrEqual(lines[2], "{\"type\":\"sample\",\"tick\":210,\"client\":3,\"origin\":[101,202,303]," ...
	                "\"health\":150,\"team\":2,\"class\":5,\"alive\":true,\"healers\":1,\"uber\":0.25," ...
	                "\"angles\":[12.5,-45.5],\"ground\":true}");
	Assert.StrEqual(lines[3], "{\"type\":\"objective\",\"tick\":220,\"contested\":1,\"frontline\":2," ...
	                "\"round_active\":true,\"owners\":[2,2,0,3,3,0,0,0],\"capping\":[0,3,0,0,0,0,0,0]}");
}

public void Test_ObjectiveSamplesComeBackInTheirFields() {
	ResetDirector();
	ObjectiveSample objective;
	MakeObjective(220, objective);
	TF2Director_AddObjective(objective);

	ObjectiveSample back;
	Assert.False(TF2Director_GetObjectiveAt(219, back), "there is no sample before tick 220");
	Assert.True(TF2Director_GetObjectiveAt(225, back));
	Assert.Equal(back.tick, 220);
	Assert.Equal(back.contestedPoint, 1);
	Assert.Equal(back.frontlinePoint, 2);
	Assert.True(back.roundActive);
	for (int index = 0; index < MAX_CONTROL_POINTS; index++) {
		Assert.Equal(back.owners[index], objective.owners[index], "owner %d", index);
		Assert.Equal(back.cappingTeams[index], objective.cappingTeams[index], "capping team %d", index);
	}
}

ObjectiveSample g_Objective;

void AddTheObjective() {
	TF2Director_AddObjective(g_Objective);
}

public void Test_ObjectiveSamplesOutOfRangeAreNativeErrors() {
	ResetDirector();
	MakeObjective(220, g_Objective);
	g_Objective.contestedPoint = -2;
	ExpectNativeError(AddTheObjective, "the ObjectiveSample's contested point -2 is not -1 to 7");
	MakeObjective(220, g_Objective);
	g_Objective.frontlinePoint = MAX_CONTROL_POINTS;
	ExpectNativeError(AddTheObjective, "the ObjectiveSample's frontline point 8 is not -1 to 7");
	MakeObjective(220, g_Objective);
	g_Objective.owners[3] = 4;
	ExpectNativeError(AddTheObjective, "is not 0 to 3");
	MakeObjective(220, g_Objective);
	g_Objective.tick = -1;
	ExpectNativeError(AddTheObjective, "the ObjectiveSample's tick must be 0 to 1073741824, not -1");

	ObjectiveSample back;
	Assert.False(TF2Director_GetObjectiveAt(MAX_LOG_TICK, back), "no sample was added");
}

int g_FactTick;
int g_FactKind;

void AddTheFact() {
	TF2Director_AddFact(g_FactTick, view_as<FactKind>(g_FactKind), 1, 2, 0, NO_POINT, 2);
}

public void Test_FactsAreCheckedForTheirTickAndKind() {
	ResetDirector();
	g_FactTick = MAX_LOG_TICK;
	g_FactKind = view_as<int>(FactKind_Jump);
	AddTheFact();
	Assert.Equal(TF2Director_FactCount(), 1);

	g_FactKind = view_as<int>(FactKind_Jump) + 1;
	ExpectNativeError(AddTheFact, "fact kind 11 is unknown");
	g_FactKind = view_as<int>(FactKind_Kill);
	g_FactTick = MAX_LOG_TICK + 1;
	ExpectNativeError(AddTheFact, "the fact's tick must be 0 to 1073741824, not 1073741825");
	g_FactTick = -1;
	ExpectNativeError(AddTheFact, "the fact's tick must be 0 to 1073741824, not -1");
	Assert.Equal(TF2Director_FactCount(), 1, "no fact was added");
}

public void Test_ALateFactIsInsertedInTickOrder() {
	ResetDirector();
	TF2Director_AddFact(300, FactKind_Damage, 1, 2, 50, NO_POINT, 2);
	TF2Director_AddFact(100, FactKind_Damage, 1, 2, 50, NO_POINT, 2);
	TF2Director_AddFact(300, FactKind_Kill, 1, 2, 0, NO_POINT, 2);
	Assert.Equal(TF2Director_FactCount(), 3);
	Assert.Equal(TF2Director_FirstFactAtOrAfter(0), 0);
	Assert.Equal(TF2Director_FirstFactAtOrAfter(101), 1, "the late fact of tick 100 comes first");
	Assert.Equal(TF2Director_FirstFactAtOrAfter(301), 3);
}

int g_SampleClient;
PlayerSample g_Sample;

void AddTheSample() {
	TF2Director_AddSample(g_SampleClient, g_Sample);
}

public void Test_PlayerSamplesAreChecked() {
	ResetDirector();
	g_SampleClient = 1;
	MakeSample(10, g_Sample);
	AddTheSample();

	g_SampleClient = 0;
	ExpectNativeError(AddTheSample, "client 0 is out of range");
	g_SampleClient = MAXPLAYERS + 1;
	ExpectNativeError(AddTheSample, "client 102 is out of range");
	g_SampleClient = 1;
	g_Sample.origin[2] = NotANumber();
	ExpectNativeError(AddTheSample, "the PlayerSample's origin must be finite");
	MakeSample(10, g_Sample);
	g_Sample.angles[1] = view_as<float>(0xFF800000);
	ExpectNativeError(AddTheSample, "the PlayerSample's yaw must be a finite number, not -inf");
	MakeSample(-5, g_Sample);
	ExpectNativeError(AddTheSample, "the PlayerSample's tick must be 0 to 1073741824, not -5");
}

void PruneBeforeTickZero() {
	TF2Director_PruneHistory(-1);
}

public void Test_HistoryIsPrunedBehindTheBroadcast() {
	ResetDirector();
	TF2Director_AddFact(100, FactKind_Damage, 1, 2, 50, NO_POINT, 2);
	TF2Director_AddFact(5000, FactKind_Damage, 1, 2, 50, NO_POINT, 2);
	TF2Director_PruneHistory(5000);
	Assert.Equal(TF2Director_FactCount(), 1, "the fact of tick 100 lies more than 10 seconds behind");
	ExpectNativeError(PruneBeforeTickZero, "the broadcast tick must be 0 to 1073741824, not -1");
}
