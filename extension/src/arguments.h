// Copyright 2026 ETF2L Contributors, Dave
//
// The plugin's values parsed at the natives' boundary: each function returns
// the value the director library may take as it is, or throws a UsageError
// that names the argument and its range. Past these, the library never sees
// a tick it cannot step through, a number that is not finite or an objective
// sample out of range. Values the library only compares or looks up with
// checks of its own (a fact's actor, a sample's team, a camera's point) are
// taken as they are.
#ifndef TF2DIRECTOR_ARGUMENTS_H
#define TF2DIRECTOR_ARGUMENTS_H

#include <string>

#include "director/director.h"
#include "director/map.h"
#include "director/math.h"
#include "director/objective.h"
#include "director/shots.h"
#include "director/snapshots.h"
#include "director/timeline.h"
#include "usage_error.h"

namespace tf2director {
namespace parse {

// The tick interval range of public/const.h (MINIMUM_TICK_INTERVAL and
// MAXIMUM_TICK_INTERVAL): every server's GetTickInterval() lies in it.
constexpr float kMinTickInterval = 0.001f;
constexpr float kMaxTickInterval = 0.1f;
// tv_delay's own range: the engine's `help tv_delay` gives min. 0 and max. 120.
constexpr float kMaxBroadcastDelay = 120.0f;
// The settings' seconds (lead time, shortest and longest shot): ten times the
// plugin cvars' largest (sm_etf2l_director_max_shot 60), so their ticks stay
// far inside an int at any tick interval above.
constexpr float kMaxSettingSeconds = 600.0f;
// Twice the world's width (public/worldsize.h, MAX_COORD_INTEGER 16384 to
// each side): a capture radius beyond it counts every player of the map.
constexpr float kMaxCaptureRadius = 65536.0f;
// The shortest longest flight of a planned rig: below a tick or two every
// move of the camera would be a jump.
constexpr float kMinRigMaxFlight = 0.1f;

// What TF2Director_SetSettings gives, before it is parsed.
struct RawSettings {
	float leadTime = 0.0f;
	float minShot = 0.0f;
	float maxShot = 0.0f;
	bool mapCameras = false;
	float captureRadius = 0.0f;
	int capturePush = 0;
	bool plannedRigs = false;
	float rigMaxFlight = 0.0f;
};

// A tick the director stores or steps to: 0 to director::kMaxLogTick, the
// ticks a timeline log keeps.
int Tick(int tick, const char *what);
float TickInterval(float seconds);
float BroadcastDelay(float seconds);
// The seconds since the previous rig step: finite and not negative.
float StepSeconds(float seconds);
float Finite(float value, const char *what);
float FiniteNotNegative(float value, const char *what);
director::Vec3 Position(director::Vec3 position, const char *what);
// A map or demo name for the timeline log's recording line, which holds it
// between quotes: no quote, backslash or control character.
std::string LogText(const std::string &text, const char *what);
director::FactKind FactKind(int kind);
// Every value of the default settings that the plugin does not set stays.
director::Settings Settings(const RawSettings &raw);
director::PlayerSample PlayerSample(const director::PlayerSample &raw);
// director::ParseObjectiveSample's ranges, as an error rather than mapped.
director::ObjectiveSample ObjectiveSample(const director::ObjectiveSample &raw);
director::MapCamera MapCamera(const director::MapCamera &raw);
director::Shot Shot(const director::Shot &raw);

} // namespace parse
} // namespace tf2director

#endif // TF2DIRECTOR_ARGUMENTS_H
