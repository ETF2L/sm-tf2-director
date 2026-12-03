// Copyright 2026 ETF2L Contributors, Dave
//
// The timeline log, the plugin's JSON lines file next to a demo.
//
// Reading (replay.inc) loads its recording, fact, sample and objective lines
// into the stores. It reads each line with yyjson and takes exactly the keys
// and defaults replay.inc takes; it differs from replay.inc's substring
// lookups only on lines the plugin never writes: a line that is no valid
// JSON object is skipped, a string with escapes is unescaped, an array
// shorter than expected leaves the rest of its values at 0 (replay.inc reads
// on past its end), lines are not cut at 1023 bytes, and values out of the
// ranges below are not taken: the reader is the boundary at which a log,
// which may be corrupt or crafted, becomes data the director trusts. A
// number beyond the float range reads as 0 (StringToFloat would give an
// infinity), so every float read is finite, and an objective sample's
// points and teams are mapped into range (ParseObjectiveSample). A player
// sample's client is 1 to kMaxPlayers (else the line is not taken), its
// origin has every component within kMaxLogCoordinate (else it is 0,0,0),
// its team is kTeamUnassigned to kTeamBlue and its class kClassUnknown to
// kClassEngineer (else 0); its health and healers are any int, which the
// director only compares.
//
// Writing (track.inc) gives the lines byte for byte as the plugin writes
// them, with SourceMod's Format: its %f writes digits by truncation, not
// rounding like printf (4.7949998 at %.2f is 4.79, 0.015f at %.6f is
// 0.014999), a negative value that truncates to zero keeps its sign ("-0"),
// and a line body longer than 511 bytes is cut there.
#pragma once

#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "director/objective.h"
#include "director/rigs.h"
#include "director/shots.h"
#include "director/snapshots.h"
#include "director/timeline.h"

namespace director {

// The ranges the reader takes a log's values in; the plugin writes only
// values inside them. A line whose tick lies outside 0 to kMaxLogTick is
// skipped (2^30 ticks are 186 days at 66 ticks a second), a recording's
// tick_interval outside kMinLogTickInterval to kMaxLogTickInterval (1000 to
// 10 ticks a second) or delay outside 0 to kMaxLogDelay seconds is left at
// its default, a sample's origin with a component beyond kMaxLogCoordinate
// units from 0 too (a TF2 world spans -16384 to 16384).
constexpr int kMaxLogTick = 1 << 30;
constexpr float kMaxLogCoordinate = 65536.0f;
constexpr float kMinLogTickInterval = 0.001f;
constexpr float kMaxLogTickInterval = 0.1f;
constexpr float kMaxLogDelay = 300.0f;

// What a log held (ReplayInfo).
struct ReplayInfo {
	// The ticks of the first and last line taken, both 0 while hasTicks is
	// false. A log may start at tick 0: the plugin's replay.inc took a
	// firstTick of 0 for "none yet", which the library does not repeat.
	bool hasTicks = false;
	int firstTick = 0;
	int lastTick = 0;
	float delay = 0.0f;
	// The recording line's tick_interval, 0 without it. The plugin replays
	// with the tick interval of the server it runs on; the library takes this
	// unless it is the plugin's %.6f truncation of the director's own (see
	// Director::LoadTimeline).
	float tickInterval = 0.0f;
	std::string map;  // up to 63 bytes, as the plugin's char[64]
	int facts = 0;
	int samples = 0;
	int objectives = 0;
	// Lines skipped for a tick out of range, and values out of range that
	// were left at their default (tick_interval, delay, a sample's origin) or
	// mapped into range (a sample's team and class, an objective sample's
	// points and teams, see ParseObjectiveSample).
	int skippedLines = 0;
	int ignoredValues = 0;
};

// The stores a log is read into.
struct ReplayStores {
	Timeline &timeline;
	Snapshots &snapshots;
	Objective &objective;
};

// Reads one line into the stores (replay.inc's LoadLine).
void LoadReplayLine(std::string_view line, ReplayInfo &info, ReplayStores stores);
// Reads every line of the log at path into the stores, which the caller has
// cleared. Returns false if the file cannot be read.
bool LoadReplayFile(const std::string &path, ReplayInfo &info, ReplayStores stores);

// SourceMod's Format of a float at precision digits (%.Nf).
std::string FormatPawnFloat(float value, int precision);

// The lines of track.inc and etf2l-director.sp, each without its newline.
std::string ShotLine(const Shot &shot, int serverTick, int broadcastTick, float score, int eventTick, int camera,
                     bool extend);
std::string FactLine(const Fact &fact);
std::string SampleLine(int client, const PlayerSample &sample);
std::string ObjectiveLine(const ObjectiveSample &sample);
std::string RigLine(int tick, int rig, const RigSample &sample);
// The same with origin and look at precision digits: the planned rigs' poses
// (their rig lines are the library's own, not the plugin's).
std::string RigLine(int tick, int rig, const RigSample &sample, int precision);
constexpr int kPlannedPosePrecision = 1;
// The lines of TimelineLog_WriteRigs: every rig that took a sample at tick.
std::vector<std::string> RigLines(const Rigs &rigs, int tick);
std::string RecordingLine(int tick, float delay, float tickInterval, const std::string &map, const std::string &file);

// A log file being written (TimelineLog_*). Writes nothing while closed.
class TimelineLogWriter {
public:
	TimelineLogWriter() = default;
	~TimelineLogWriter() { Close(); }
	TimelineLogWriter(const TimelineLogWriter &) = delete;
	TimelineLogWriter &operator=(const TimelineLogWriter &) = delete;

	// Opens a log at exactly this path, emptied. Returns false if it cannot.
	bool OpenAt(const std::string &path);
	void Close();
	bool IsOpen() const { return file_ != nullptr; }
	// True once a line or the close of the log opened last could not be
	// written whole (a full disk, an I/O error): the file lacks lines. Holds
	// after Close, until the next OpenAt.
	bool Failed() const { return failed_; }

	// Writes a line and its newline.
	void WriteLine(const std::string &line);
	void WriteShot(const Shot &shot, int serverTick, int broadcastTick, float score, int eventTick, int camera,
	               bool extend);
	void WriteFact(const Fact &fact);
	void WriteSample(int client, const PlayerSample &sample);
	void WriteObjective(const ObjectiveSample &sample);
	void WriteRigs(const Rigs &rigs, int tick);

private:
	std::FILE *file_ = nullptr;
	bool failed_ = false;
};

}  // namespace director
