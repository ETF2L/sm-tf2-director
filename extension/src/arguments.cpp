// Copyright 2026 ETF2L Contributors, Dave

#include "arguments.h"

#include <cmath>
#include <cstdio>

#include "director/timeline_log.h"

namespace tf2director {
namespace parse {

namespace {

std::string Describe(float value)
{
	char text[32];
	std::snprintf(text, sizeof(text), "%g", static_cast<double>(value));
	return text;
}

float InRange(float value, float lowest, float highest, const char *what)
{
	if (!std::isfinite(value) || value < lowest || value > highest)
		throw UsageError(std::string(what) + " must be " + Describe(lowest) + " to " + Describe(highest) + ", not " +
		                 Describe(value));
	return value;
}

} // namespace

int Tick(int tick, const char *what)
{
	if (tick < 0 || tick > director::kMaxLogTick)
		throw UsageError(std::string(what) + " must be 0 to " + std::to_string(director::kMaxLogTick) + ", not " +
		                 std::to_string(tick));
	return tick;
}

float TickInterval(float seconds)
{
	return InRange(seconds, kMinTickInterval, kMaxTickInterval, "the tick interval");
}

float BroadcastDelay(float seconds)
{
	return InRange(seconds, 0.0f, kMaxBroadcastDelay, "the broadcast delay");
}

float StepSeconds(float seconds)
{
	return FiniteNotNegative(seconds, "the rig step's seconds");
}

float Finite(float value, const char *what)
{
	if (!std::isfinite(value))
		throw UsageError(std::string(what) + " must be a finite number, not " + Describe(value));
	return value;
}

float FiniteNotNegative(float value, const char *what)
{
	if (!std::isfinite(value) || value < 0.0f)
		throw UsageError(std::string(what) + " must be a finite number of 0 or more, not " + Describe(value));
	return value;
}

director::Vec3 Position(director::Vec3 position, const char *what)
{
	if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z))
		throw UsageError(std::string(what) + " must be finite, not " + Describe(position.x) + " " +
		                 Describe(position.y) + " " + Describe(position.z));
	return position;
}

std::string LogText(const std::string &text, const char *what)
{
	for (unsigned char character : text) {
		if (character == '"' || character == '\\' || character < 0x20)
			throw UsageError(std::string(what) + " must not hold quotes, backslashes or control characters: " +
			                 text);
	}
	return text;
}

director::FactKind FactKind(int kind)
{
	if (kind < static_cast<int>(director::FactKind::Kill) || kind > static_cast<int>(director::FactKind::Jump))
		throw UsageError("fact kind " + std::to_string(kind) + " is unknown");
	return static_cast<director::FactKind>(kind);
}

director::Settings Settings(const RawSettings &raw)
{
	director::Settings settings;
	settings.leadTime = InRange(raw.leadTime, 0.0f, kMaxSettingSeconds, "the lead time");
	settings.minShot = InRange(raw.minShot, 0.0f, kMaxSettingSeconds, "the shortest shot");
	settings.maxShot = InRange(raw.maxShot, 0.0f, kMaxSettingSeconds, "the longest shot");
	if (settings.minShot > settings.maxShot)
		throw UsageError("the shortest shot (" + Describe(settings.minShot) + " seconds) must not be longer than " +
		                 "the longest (" + Describe(settings.maxShot) + " seconds)");
	settings.mapCameras = raw.mapCameras;
	settings.captureRadius = InRange(raw.captureRadius, 0.0f, kMaxCaptureRadius, "the capture radius");
	if (raw.capturePush < 0 || raw.capturePush > director::kMaxPlayers)
		throw UsageError("the capture push must be 0 to " + std::to_string(director::kMaxPlayers) + " players, not " +
		                 std::to_string(raw.capturePush));
	settings.capturePush = raw.capturePush;
	settings.plannedRigs = raw.plannedRigs;
	settings.rigMaxFlight = InRange(raw.rigMaxFlight, kMinRigMaxFlight, kMaxSettingSeconds, "the rig's longest flight");
	return settings;
}

director::PlayerSample PlayerSample(const director::PlayerSample &raw)
{
	director::PlayerSample sample = raw;
	sample.tick = Tick(raw.tick, "the PlayerSample's tick");
	sample.origin = Position(raw.origin, "the PlayerSample's origin");
	sample.uberCharge = Finite(raw.uberCharge, "the PlayerSample's uberCharge");
	sample.angles[0] = Finite(raw.angles[0], "the PlayerSample's pitch");
	sample.angles[1] = Finite(raw.angles[1], "the PlayerSample's yaw");
	return sample;
}

director::ObjectiveSample ObjectiveSample(const director::ObjectiveSample &raw)
{
	Tick(raw.tick, "the ObjectiveSample's tick");
	director::ParsedObjectiveSample parsed = director::ParseObjectiveSample(raw);
	if (!parsed.problem.empty())
		throw UsageError("the ObjectiveSample's " + parsed.problem);
	return parsed.sample;
}

director::MapCamera MapCamera(const director::MapCamera &raw)
{
	director::MapCamera camera = raw;
	camera.origin = Position(raw.origin, "the MapCamera's origin");
	camera.angles = Position(raw.angles, "the MapCamera's angles");
	camera.fov = Finite(raw.fov, "the MapCamera's fov");
	return camera;
}

director::Shot Shot(const director::Shot &raw)
{
	int kind = static_cast<int>(raw.kind);
	if (kind < static_cast<int>(director::ShotKind::FirstPerson) || kind > static_cast<int>(director::ShotKind::Rig))
		throw UsageError("shot kind " + std::to_string(kind) + " is unknown");

	director::Shot shot = raw;
	shot.position = Position(raw.position, "the Shot's position");
	shot.angles = Position(raw.angles, "the Shot's angles");
	shot.fov = Finite(raw.fov, "the Shot's fov");
	shot.duration = FiniteNotNegative(raw.duration, "the Shot's duration");
	return shot;
}

} // namespace parse
} // namespace tf2director
