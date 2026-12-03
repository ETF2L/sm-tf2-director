// Copyright 2026 ETF2L Contributors, Dave
//
// The plugin's replay command in one go (StartReplay and its frame-sliced
// phases): reads a timeline log into the stores, steps the rigs over its
// samples every kReplayRigStepTicks with their lines written as they sample,
// then runs the policy at the director's cadence with the shot lines written,
// into one output log.
#pragma once

#include <string>

#include "director/director.h"
#include "director/world.h"

namespace director {

enum class ReplayResult {
	Done,
	CannotRead,   // the timeline log cannot be read
	CannotWrite,  // the output log cannot be written
	TooLong,      // the log's ticks span more than kMaxReplaySeconds
};

// The longest span of ticks a replay steps through: a day. Every recorded
// match is far shorter; a log spanning more is corrupt, and replaying it
// would hold the game server's thread for hours.
constexpr float kMaxReplaySeconds = 24.0f * 60.0f * 60.0f;

// True if the log's ticks span at most kMaxReplaySeconds at tickInterval.
bool IsReplayableSpan(const ReplayInfo &info, float tickInterval);

// What a replay did, for the plugin's "Replay finished" line.
struct ReplayRun {
	ReplayInfo info;
	int cuts = 0;
	int rigSamples = 0;
};

// Replays the timeline log at timelinePath through the director, whose
// stores it resets, into the log at outputPath; a log that spans more than
// kMaxReplaySeconds is read but not replayed (TooLong), nothing written. serverTick is what the shot
// lines give as their "tick", the plugin's GetGameTickCount(). CannotWrite
// also tells a replay whose output log lost lines on the way
// (TimelineLogWriter::Failed): run holds the whole replay, the file not.
ReplayResult RunReplay(Director &director, const std::string &timelinePath, const std::string &outputPath,
                       int serverTick, const World &world, ReplayRun &run);

}  // namespace director
