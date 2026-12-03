// Copyright 2026 ETF2L Contributors, Dave
//
// The natives of tf2director.inc. Each runs inside Guarded, which checks the
// argument count the plugin passed and turns a UsageError of the plugin and
// any error of the library into a native error. The plugin's values are
// parsed at this boundary (arguments.h) before the library takes them.

#include "extension.h"

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>

#include "arguments.h"
#include "cells.h"
#include "director/candidates.h"
#include "director/replay.h"
#include "director/rig_programs.h"
#include "director/timeline_log.h"

namespace tf2director {

namespace {

constexpr const char *kTimelineLogSuffix = ".timeline.jsonl";

using NativeBody = cell_t (*)(IPluginContext *, const cell_t *);

// SourcePawn passes a native exactly the arguments of its declaration, the
// defaults included, and checks nothing against the extension: another count
// means the plugin was compiled against another tf2director.inc, and the
// native would read past the arguments.
cell_t Guarded(IPluginContext *context, const cell_t *params, const char *name, int argumentCount, NativeBody body)
{
	if (params[0] != argumentCount)
		return context->ThrowNativeError("%s takes %d arguments, the plugin passed %d: it was compiled against "
		                                 "another tf2director.inc",
		                                 name, argumentCount, static_cast<int>(params[0]));
	try {
		return body(context, params);
	} catch (const UsageError &error) {
		return context->ThrowNativeError("%s", error.what());
	} catch (const std::exception &error) {
		return context->ThrowNativeError("director library: %s", error.what());
	} catch (...) {
		return context->ThrowNativeError("director library: an unknown error");
	}
}

director::Director &Director()
{
	return g_TF2Director.Live().Get();
}

// The count cells of a plugin's array at address. SourcePawn checks an
// address, not a range: the first and the last cell are both checked, so the
// array lies inside the plugin's memory.
cell_t *CellsAt(IPluginContext *context, cell_t address, int count)
{
	cell_t *cells = nullptr;
	int error = context->LocalToPhysAddr(address, &cells);
	if (error != SP_ERROR_NONE)
		throw UsageError("an array argument is not in the plugin's memory (SourcePawn error " +
		                 std::to_string(error) + ")");

	// Unsigned, so an address near the top wraps (to one SourcePawn rejects)
	// instead of overflowing.
	cell_t *last = nullptr;
	cell_t lastAddress = static_cast<cell_t>(static_cast<uint32_t>(address) +
	                                         static_cast<uint32_t>(count - 1) * sizeof(cell_t));
	error = context->LocalToPhysAddr(lastAddress, &last);
	if (error != SP_ERROR_NONE)
		throw UsageError("an array argument of " + std::to_string(count) +
		                 " cells runs past the plugin's memory (SourcePawn error " + std::to_string(error) + ")");
	return cells;
}

// The cells of an enum struct argument, whose size the plugin gave.
cell_t *StructAt(IPluginContext *context, cell_t address, cell_t size, int expected, const char *name)
{
	if (size != expected)
		throw UsageError(std::string(name) + " has " + std::to_string(size) + " cells, tf2director expects " +
		                 std::to_string(expected) + ": the plugin was compiled against another tf2director.inc");
	return CellsAt(context, address, expected);
}

std::string StringAt(IPluginContext *context, cell_t address)
{
	char *text = nullptr;
	int error = context->LocalToString(address, &text);
	if (error != SP_ERROR_NONE)
		throw UsageError("a string argument is not in the plugin's memory (SourcePawn error " +
		                 std::to_string(error) + ")");
	return text;
}

director::Vec3 Vec3At(IPluginContext *context, cell_t address, const char *what)
{
	cell_t *cells = CellsAt(context, address, 3);
	return parse::Position(director::Vec3{sp_ctof(cells[0]), sp_ctof(cells[1]), sp_ctof(cells[2])}, what);
}

// A path relative to the game folder, as SourceMod's OpenFile takes it.
std::string GamePath(const std::string &path)
{
	char built[PLATFORM_MAX_PATH];
	smutils->BuildPath(Path_Game, built, sizeof(built), "%s", path.c_str());
	return built;
}

// TimelineLog_Open's path: the demo's, without .dem, with the log's suffix.
std::string TimelineLogPathOf(const std::string &demoFilename)
{
	std::string path = demoFilename;
	if (path.size() > 4 && strcasecmp(path.c_str() + path.size() - 4, ".dem") == 0)
		path.resize(path.size() - 4);
	return path + kTimelineLogSuffix;
}

// ------------------------------------------------------------ map, settings

// native void TF2Director_Reset(const char[] map, float tickInterval);
cell_t Native_Reset(IPluginContext *context, const cell_t *params)
{
	std::string map = parse::LogText(StringAt(context, params[1]), "the map's name");
	float tickInterval = parse::TickInterval(sp_ctof(params[2]));
	g_TF2Director.Live().Reset(map, tickInterval);
	g_TF2Director.SetDriver(plsys->FindPluginByContext(context->GetContext()));
	return 0;
}

// native void TF2Director_SetSettings(float leadTime, float minShot, float maxShot, bool mapCameras,
//                                      float captureRadius, int capturePush, bool plannedRigs,
//                                      float rigMaxFlight);
cell_t Native_SetSettings(IPluginContext *context, const cell_t *params)
{
	parse::RawSettings raw;
	raw.leadTime = sp_ctof(params[1]);
	raw.minShot = sp_ctof(params[2]);
	raw.maxShot = sp_ctof(params[3]);
	raw.mapCameras = params[4] != 0;
	raw.captureRadius = sp_ctof(params[5]);
	raw.capturePush = params[6];
	raw.plannedRigs = params[7] != 0;
	raw.rigMaxFlight = sp_ctof(params[8]);
	director::Settings settings = parse::Settings(raw);
	Director().SetSettings(settings);
	return 0;
}

// native void TF2Director_SetBroadcastDelay(float seconds);
cell_t Native_SetBroadcastDelay(IPluginContext *context, const cell_t *params)
{
	float seconds = parse::BroadcastDelay(sp_ctof(params[1]));
	Director().SetBroadcastDelay(seconds);
	return 0;
}

// native void TF2Director_AddCamera(const any[] camera, int size = sizeof(MapCamera));
cell_t Native_AddCamera(IPluginContext *context, const cell_t *params)
{
	cell_t *cells = StructAt(context, params[1], params[2], kMapCameraCells, "MapCamera");
	g_TF2Director.Live().AddCamera(parse::MapCamera(ReadMapCamera(cells)));
	return 0;
}

// native int TF2Director_CameraCount();
cell_t Native_CameraCount(IPluginContext *context, const cell_t *params)
{
	return Director().GetCameras().Count();
}

// native bool TF2Director_GetCamera(int index, any[] camera, int size = sizeof(MapCamera));
cell_t Native_GetCamera(IPluginContext *context, const cell_t *params)
{
	cell_t *cells = StructAt(context, params[2], params[3], kMapCameraCells, "MapCamera");
	director::MapCamera camera;
	if (!Director().GetCameras().Get(params[1], camera))
		return 0;
	WriteMapCamera(camera, cells);
	return 1;
}

// native void TF2Director_ClearControlPoints();
cell_t Native_ClearControlPoints(IPluginContext *context, const cell_t *params)
{
	g_TF2Director.Live().ClearControlPoints();
	return 0;
}

// native int TF2Director_AddControlPoint(const float position[3]);
cell_t Native_AddControlPoint(IPluginContext *context, const cell_t *params)
{
	return g_TF2Director.Live().AddControlPoint(Vec3At(context, params[1], "the control point's position"));
}

// native int TF2Director_ControlPointCount();
cell_t Native_ControlPointCount(IPluginContext *context, const cell_t *params)
{
	return Director().GetObjective().PointCount();
}

// native int TF2Director_FindCameraForPoint(int point);
cell_t Native_FindCameraForPoint(IPluginContext *context, const cell_t *params)
{
	const director::MapInfo &map = Director().Map();
	int index = params[1];
	if (index < 0 || index >= static_cast<int>(map.points.size()))
		throw UsageError("control point " + std::to_string(index) + " is not one of the director's " +
		                 std::to_string(map.points.size()));
	director::ControlPointState point;
	point.index = index;
	point.position = map.points[static_cast<size_t>(index)].position;
	return director::FindCameraForPoint(Director().GetCameras(), g_TF2Director.World(), point);
}

// ------------------------------------------------------------------- stores

// native void TF2Director_AddFact(int tick, FactKind kind, int actor, int affected, int amount, int point,
//                                  int team, int detail = 0);
cell_t Native_AddFact(IPluginContext *context, const cell_t *params)
{
	int tick = parse::Tick(params[1], "the fact's tick");
	director::FactKind kind = parse::FactKind(params[2]);

	director::Fact fact;
	fact.Set(tick, kind, params[3], params[4], params[5], params[6], params[7]);
	fact.detail = params[8];
	director::Director &director = Director();
	director.GetTimeline().Add(fact);
	director.Log().WriteFact(fact);
	return 0;
}

// native int TF2Director_FactCount();
cell_t Native_FactCount(IPluginContext *context, const cell_t *params)
{
	return Director().GetTimeline().Length();
}

// native int TF2Director_FirstFactAtOrAfter(int tick);
cell_t Native_FirstFactAtOrAfter(IPluginContext *context, const cell_t *params)
{
	return Director().GetTimeline().FirstIndexAtOrAfter(params[1]);
}

// native void TF2Director_AddSample(int client, const any[] sample, int size = sizeof(PlayerSample));
cell_t Native_AddSample(IPluginContext *context, const cell_t *params)
{
	cell_t *cells = StructAt(context, params[2], params[3], kPlayerSampleCells, "PlayerSample");
	director::PlayerSample sample = parse::PlayerSample(ReadPlayerSample(cells));
	director::Director &director = Director();
	if (!director.GetSnapshots().Add(params[1], sample))
		throw UsageError("client " + std::to_string(params[1]) + " is out of range");
	director.Log().WriteSample(params[1], sample);
	return 0;
}

// native void TF2Director_AddObjective(const any[] sample, int size = sizeof(ObjectiveSample));
cell_t Native_AddObjective(IPluginContext *context, const cell_t *params)
{
	cell_t *cells = StructAt(context, params[1], params[2], kObjectiveSampleCells, "ObjectiveSample");
	director::ObjectiveSample sample = parse::ObjectiveSample(ReadObjectiveSample(cells));
	director::Director &director = Director();
	director.GetObjective().AddSample(sample);
	director.Log().WriteObjective(sample);
	return 0;
}

// native bool TF2Director_GetObjectiveAt(int tick, any[] sample, int size = sizeof(ObjectiveSample));
cell_t Native_GetObjectiveAt(IPluginContext *context, const cell_t *params)
{
	cell_t *cells = StructAt(context, params[2], params[3], kObjectiveSampleCells, "ObjectiveSample");
	director::ObjectiveSample sample;
	if (!Director().GetObjective().GetAt(params[1], sample))
		return 0;
	WriteObjectiveSample(sample, cells);
	return 1;
}

// native void TF2Director_PruneHistory(int broadcastTick);
cell_t Native_PruneHistory(IPluginContext *context, const cell_t *params)
{
	Director().PruneHistory(parse::Tick(params[1], "the broadcast tick"));
	return 0;
}

// --------------------------------------------------------------------- rigs

// native void TF2Director_SetRigSubject(int client, bool alive, bool onGround, const float eye[3],
//                                        const float angles[2]);
cell_t Native_SetRigSubject(IPluginContext *context, const cell_t *params)
{
	director::RigSubject subject;
	subject.present = true;
	subject.alive = params[2] != 0;
	subject.onGround = params[3] != 0;
	subject.eye = Vec3At(context, params[4], "the rig subject's eye");
	cell_t *angles = CellsAt(context, params[5], 2);
	subject.angles[0] = parse::Finite(sp_ctof(angles[0]), "the rig subject's pitch");
	subject.angles[1] = parse::Finite(sp_ctof(angles[1]), "the rig subject's yaw");
	g_TF2Director.Live().SetRigSubject(params[1], subject);
	return 0;
}

// native bool TF2Director_StepRigs(int tick, float dt);
cell_t Native_StepRigs(IPluginContext *context, const cell_t *params)
{
	int tick = parse::Tick(params[1], "the rig step's tick");
	float dt = parse::StepSeconds(sp_ctof(params[2]));
	return g_TF2Director.Live().StepRigs(tick, dt, g_TF2Director.World());
}

// native bool TF2Director_GetRigPose(int rig, float origin[3], float look[3], bool &jumped);
cell_t Native_GetRigPose(IPluginContext *context, const cell_t *params)
{
	const RigPose &pose = g_TF2Director.Live().PoseOf(params[1]);
	cell_t *originCells = CellsAt(context, params[2], 3);
	cell_t *lookCells = CellsAt(context, params[3], 3);
	cell_t *jumpedCell = CellsAt(context, params[4], 1);
	if (!pose.running)
		return 0;
	WriteVec3(pose.origin, originCells);
	WriteVec3(pose.look, lookCells);
	*jumpedCell = pose.jumped ? 1 : 0;
	return 1;
}

// native int TF2Director_RigClearChoices(const float look[3], float distance, int &firstClear);
cell_t Native_RigClearChoices(IPluginContext *context, const cell_t *params)
{
	director::Vec3 look = Vec3At(context, params[1], "the look point");
	float distance = parse::FiniteNotNegative(sp_ctof(params[2]), "the distance");
	cell_t *firstClearCell = CellsAt(context, params[3], 1);
	int firstClear = -1;
	int clear = director::RigsDebugClearChoices(Director(), look, distance, g_TF2Director.World(), firstClear);
	*firstClearCell = firstClear;
	return clear;
}

// ----------------------------------------------------------------- director

// native DirectorDecision TF2Director_Decide(int broadcastTick, any[] shot, int size = sizeof(Shot));
cell_t Native_Decide(IPluginContext *context, const cell_t *params)
{
	int broadcastTick = parse::Tick(params[1], "the broadcast tick");
	cell_t *cells = StructAt(context, params[2], params[3], kShotCells, "Shot");
	director::ShotDecision decided = g_TF2Director.Live().Decide(broadcastTick, g_TF2Director.World());
	if (decided.decision != director::Decision::Keep)
		WriteShot(decided.shot, cells);
	return static_cast<cell_t>(decided.decision);
}

// native void TF2Director_StartShot(int serverTick);
cell_t Native_StartShot(IPluginContext *context, const cell_t *params)
{
	g_TF2Director.Live().StartShot(parse::Tick(params[1], "the server tick"));
	return 0;
}

// native void TF2Director_ForgetCurrentShot();
cell_t Native_ForgetCurrentShot(IPluginContext *context, const cell_t *params)
{
	g_TF2Director.Live().ForgetCurrentShot();
	return 0;
}

// native void TF2Director_FinishStep(int broadcastTick);
cell_t Native_FinishStep(IPluginContext *context, const cell_t *params)
{
	int broadcastTick = parse::Tick(params[1], "the broadcast tick");
	g_TF2Director.Live().FinishStep(broadcastTick, g_TF2Director.World());
	return 0;
}

// native bool TF2Director_GetPlannedShot(int &rig, int &pair, int &sceneStartTick);
cell_t Native_GetPlannedShot(IPluginContext *context, const cell_t *params)
{
	cell_t *rigCell = CellsAt(context, params[1], 1);
	cell_t *pairCell = CellsAt(context, params[2], 1);
	cell_t *startCell = CellsAt(context, params[3], 1);
	PlannedShot shot;
	if (!g_TF2Director.Live().GetPlannedShot(shot))
		return 0;
	*rigCell = shot.rig;
	*pairCell = shot.pair;
	*startCell = shot.sceneStartTick;
	return 1;
}

// native bool TF2Director_GetPlannedPose(int tick, float origin[3], float look[3]);
cell_t Native_GetPlannedPose(IPluginContext *context, const cell_t *params)
{
	int tick = parse::Tick(params[1], "the pose's tick");
	cell_t *originCells = CellsAt(context, params[2], 3);
	cell_t *lookCells = CellsAt(context, params[3], 3);
	director::Vec3 origin;
	director::Vec3 look;
	if (!g_TF2Director.Live().PlannedPoseAt(tick, origin, look))
		return 0;
	WriteVec3(origin, originCells);
	WriteVec3(look, lookCells);
	return 1;
}

// native int TF2Director_GetStepTimes(float &median, float &p99, float &max);
cell_t Native_GetStepTimes(IPluginContext *context, const cell_t *params)
{
	cell_t *medianCell = CellsAt(context, params[1], 1);
	cell_t *p99Cell = CellsAt(context, params[2], 1);
	cell_t *maxCell = CellsAt(context, params[3], 1);
	StepTimes times = g_TF2Director.Live().GetStepTimes();
	if (times.steps == 0)
		return 0;
	*medianCell = sp_ftoc(times.median);
	*p99Cell = sp_ftoc(times.p99);
	*maxCell = sp_ftoc(times.max);
	return times.steps;
}

// native bool TF2Director_GetCurrentShot(any[] shot, any[] onAir, int shotSize = sizeof(Shot),
//                                         int onAirSize = sizeof(ShotOnAir));
cell_t Native_GetCurrentShot(IPluginContext *context, const cell_t *params)
{
	cell_t *shotCells = StructAt(context, params[1], params[3], kShotCells, "Shot");
	cell_t *onAirCells = StructAt(context, params[2], params[4], kShotOnAirCells, "ShotOnAir");
	const director::CurrentShot &current = Director().Current();
	WriteShot(current.shot, shotCells);
	WriteShotOnAir(current, onAirCells);
	return current.has;
}

// native int TF2Director_ShotBroadcasts(const any[] shot, bool afterFixedShot, int modeResetTarget,
//                                        int rigCamera, int rigLook, any[] first, any[] second,
//                                        int shotSize = sizeof(Shot), int broadcastSize = sizeof(Broadcast));
cell_t Native_ShotBroadcasts(IPluginContext *context, const cell_t *params)
{
	cell_t *shotCells = StructAt(context, params[1], params[8], kShotCells, "Shot");
	cell_t *firstCells = StructAt(context, params[6], params[9], kBroadcastCells, "Broadcast");
	cell_t *secondCells = StructAt(context, params[7], params[9], kBroadcastCells, "Broadcast");
	// The broadcasts need no director, but every native but Reset is a
	// native error without one, as the include says.
	Director();
	director::ShotBroadcastList broadcasts;
	int count = director::ShotBroadcasts(parse::Shot(ReadShot(shotCells)), params[2] != 0, params[3], params[4],
	                                     params[5], broadcasts);
	if (count > 0)
		WriteBroadcast(broadcasts[0], firstCells);
	if (count > 1)
		WriteBroadcast(broadcasts[1], secondCells);
	return count;
}

// ---------------------------------------------------------------------- log

// native bool TF2Director_OpenLog(const char[] demoFilename, int tick, float delay, float tickInterval,
//                                  const char[] map);
cell_t Native_OpenLog(IPluginContext *context, const cell_t *params)
{
	std::string demoFilename = parse::LogText(StringAt(context, params[1]), "the demo's file name");
	int tick = parse::Tick(params[2], "the recording's tick");
	float delay = parse::BroadcastDelay(sp_ctof(params[3]));
	float tickInterval = parse::TickInterval(sp_ctof(params[4]));
	std::string map = parse::LogText(StringAt(context, params[5]), "the map's name");

	director::TimelineLogWriter &log = Director().Log();
	log.Close();
	if (!log.OpenAt(GamePath(TimelineLogPathOf(demoFilename))))
		return 0;
	log.WriteLine(director::RecordingLine(tick, delay, tickInterval, map, demoFilename));
	return 1;
}

// native bool TF2Director_CloseLog();
cell_t Native_CloseLog(IPluginContext *context, const cell_t *params)
{
	return g_TF2Director.Live().CloseLog();
}

// native bool TF2Director_IsLogOpen();
cell_t Native_IsLogOpen(IPluginContext *context, const cell_t *params)
{
	return Director().Log().IsOpen();
}

// ------------------------------------------------------------------- replay

// native DirectorReplayResult TF2Director_Replay(const char[] timeline, const char[] output, int serverTick,
//                                                 any[] run, int size = sizeof(DirectorReplay));
cell_t Native_Replay(IPluginContext *context, const cell_t *params)
{
	std::string timeline = StringAt(context, params[1]);
	std::string output = StringAt(context, params[2]);
	int serverTick = parse::Tick(params[3], "the server tick");
	cell_t *cells = StructAt(context, params[4], params[5], kReplayCells, "DirectorReplay");

	const director::Director &live = Director();
	auto replaying = std::make_unique<director::Director>(live.Map(), live.GetSettings());
	replaying->SetTickInterval(live.TickInterval());

	director::ReplayRun run;
	director::ReplayResult result = director::RunReplay(*replaying, GamePath(timeline), GamePath(output), serverTick,
	                                                    g_TF2Director.World(), run);
	WriteReplayRun(run, cells);
	return static_cast<cell_t>(result);
}

} // namespace

// Each native with the number of arguments of its declaration in
// tf2director.inc, defaults included.
#define TF2DIRECTOR_NATIVE(name, argumentCount)                                                                      \
	{                                                                                                                \
		"TF2Director_" #name, [](IPluginContext *context, const cell_t *params) -> cell_t {                         \
			return Guarded(context, params, "TF2Director_" #name, argumentCount, Native_##name);                     \
		}                                                                                                            \
	}

const sp_nativeinfo_t kNatives[] = {
	TF2DIRECTOR_NATIVE(Reset, 2),
	TF2DIRECTOR_NATIVE(SetSettings, 8),
	TF2DIRECTOR_NATIVE(SetBroadcastDelay, 1),
	TF2DIRECTOR_NATIVE(AddCamera, 2),
	TF2DIRECTOR_NATIVE(CameraCount, 0),
	TF2DIRECTOR_NATIVE(GetCamera, 3),
	TF2DIRECTOR_NATIVE(ClearControlPoints, 0),
	TF2DIRECTOR_NATIVE(AddControlPoint, 1),
	TF2DIRECTOR_NATIVE(ControlPointCount, 0),
	TF2DIRECTOR_NATIVE(FindCameraForPoint, 1),
	TF2DIRECTOR_NATIVE(AddFact, 8),
	TF2DIRECTOR_NATIVE(FactCount, 0),
	TF2DIRECTOR_NATIVE(FirstFactAtOrAfter, 1),
	TF2DIRECTOR_NATIVE(AddSample, 3),
	TF2DIRECTOR_NATIVE(AddObjective, 2),
	TF2DIRECTOR_NATIVE(GetObjectiveAt, 3),
	TF2DIRECTOR_NATIVE(PruneHistory, 1),
	TF2DIRECTOR_NATIVE(SetRigSubject, 5),
	TF2DIRECTOR_NATIVE(StepRigs, 2),
	TF2DIRECTOR_NATIVE(GetRigPose, 4),
	TF2DIRECTOR_NATIVE(RigClearChoices, 3),
	TF2DIRECTOR_NATIVE(Decide, 3),
	TF2DIRECTOR_NATIVE(StartShot, 1),
	TF2DIRECTOR_NATIVE(ForgetCurrentShot, 0),
	TF2DIRECTOR_NATIVE(FinishStep, 1),
	TF2DIRECTOR_NATIVE(GetPlannedShot, 3),
	TF2DIRECTOR_NATIVE(GetPlannedPose, 3),
	TF2DIRECTOR_NATIVE(GetStepTimes, 3),
	TF2DIRECTOR_NATIVE(GetCurrentShot, 4),
	TF2DIRECTOR_NATIVE(ShotBroadcasts, 9),
	TF2DIRECTOR_NATIVE(OpenLog, 5),
	TF2DIRECTOR_NATIVE(CloseLog, 0),
	TF2DIRECTOR_NATIVE(IsLogOpen, 0),
	TF2DIRECTOR_NATIVE(Replay, 5),
	{nullptr, nullptr},
};

#undef TF2DIRECTOR_NATIVE

} // namespace tf2director
