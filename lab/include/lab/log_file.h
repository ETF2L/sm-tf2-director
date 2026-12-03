// Copyright 2026 ETF2L Contributors, Dave
//
// The lines of a timeline log (recording, fact, sample, objective) and of a
// replay output (rig, shot) as the lab reads them: every line of a file, in
// file order. A line that is no JSON object is skipped, as shot-metrics.py
// skips it; a line of a known type without a key the plugin always writes
// is an error. Objective lines and unknown types are ignored.
//
// The reader is the lab's boundary for values the plugin writes only in
// range, as the library's reader (director/timeline_log.h) is the
// director's: an integer beyond the int range, a tick (but a shot's server
// tick) outside 0 to director::kMaxLogTick, a recording's tick_interval
// outside director::kMinLogTickInterval to kMaxLogTickInterval and a
// position (a sample's or rig's origin, a rig's look point, a shot's
// position) with a coordinate beyond director::kMaxLogCoordinate are
// errors too. So differences of ticks fit an int and every rig and player
// position stays within a float.
#pragma once

#include <array>
#include <string>
#include <vector>

namespace lab {

struct RecordingEntry {
	int tick = 0;
	double tickInterval = 0.0;
	double delay = 0.0;
	std::string map;
};

struct ShotEntry {
	int tick = 0;
	int broadcastTick = 0;
	std::string kind;  // first_person, rig or fixed
	int target = 0;
	int target2 = 0;
	int camera = -1;
	int rig = -1;
	std::array<double, 3> position{};
	std::array<double, 2> angles{};  // pitch, yaw
	double fov = 0.0;
	double duration = 0.0;  // seconds
	std::string reason;
	double score = 0.0;
	int eventTick = 0;
	bool extend = false;
};

struct RigEntry {
	int tick = 0;
	int rig = 0;
	std::array<double, 3> origin{};
	std::array<double, 3> look{};
	bool usable = false;
	bool jumped = false;
	int cause = 0;
};

struct SampleEntry {
	int tick = 0;
	int client = 0;
	std::array<double, 3> origin{};
	int health = 0;
	int team = 0;
	int playerClass = 0;
	bool alive = false;
	double yaw = 0.0;
};

struct FactEntry {
	int tick = 0;
	std::string kind;
	int actor = 0;
	int affected = 0;
	int amount = 0;
	int point = 0;
	int team = 0;
};

struct LogFile {
	std::string path;
	std::vector<RecordingEntry> recordings;
	std::vector<ShotEntry> shots;
	std::vector<RigEntry> rigs;
	std::vector<SampleEntry> samples;
	std::vector<FactEntry> facts;
};

// Reads every line of the file. Throws LabError when it cannot be read or a
// line misses a key.
LogFile ReadLogFile(const std::string &path);

// The tick interval of the files' last recording line, in file order, or
// the fallback without one (shot-metrics.py's 0.015).
double TickIntervalOf(const std::vector<const LogFile *> &files, double fallback = 0.015);

// True for a tick interval the library's reader takes: within
// director::kMinLogTickInterval to kMaxLogTickInterval as a float.
bool IsLogTickInterval(double interval);

// A tick computed in floating point, such as a tick plus some seconds at
// the tick interval, clamped to the int range; NaN is a LabError.
int ClampedTick(double tick);

// The file name without its directories.
std::string BaseName(const std::string &path);

}  // namespace lab
