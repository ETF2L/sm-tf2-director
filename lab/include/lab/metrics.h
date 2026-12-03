// Copyright 2026 ETF2L Contributors, Dave
//
// What irritates viewers in a cut, as etf2l-director's former shot-metrics.py
// measured it: cuts per minute, shot lengths, time on dead players, back and
// forth between the same players, rig shots across a rig jump, long runs of
// first person and how many kills were shown. The same computations in the
// same order, so the text is byte for byte the script's.
#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "lab/log_file.h"
#include "yyjson.h"

namespace lab {

// What the metrics read: shots and rigs from the first file only, samples and
// facts from every file (a replay output and its timeline).
struct MetricsInput {
	double interval = 0.015;
	std::vector<ShotEntry> shots;
	std::map<int, std::vector<RigEntry>> rigs;                     // by rig index, in file order
	std::map<int, std::vector<std::pair<int, bool>>> samples;     // by client: tick, alive, in file order
	std::vector<FactEntry> facts;
};

MetricsInput MetricsInputOf(const std::vector<const LogFile *> &files);

// The warning for logs that hold no samples and no facts, as a replay output
// without its timeline: the time on dead players then reads zero and the
// kills framed are left out. Names `path` and ends in `remedy`; empty when
// the logs hold samples or facts.
std::string MissingTimelineWarning(const std::vector<const LogFile *> &files, const std::string &path,
                                   const std::string &remedy);

// A shot that stayed on a dead player for over 1.6 seconds.
struct DeadRun {
	double seconds = 0.0;  // rounded to 0.1, as the script's round(x, 1)
	std::string reason;
	std::string kind;
	int target = 0;
	long long startSecond = 0;  // round(broadcast_tick * interval)
	int broadcastTick = 0;
};

struct KindCount {
	std::string name;  // kind/reason
	int count = 0;
};

struct Metrics {
	int cuts = 0;  // 0: "no shots"
	int totalTicks = 0;
	double minutes = 0.0;
	double cutsPerMinute = 0.0;
	double medianLength = 0.0;
	int shortShots = 0;  // under 2 seconds
	double shortPercent = 0.0;
	double longestLength = 0.0;
	double deadSeconds = 0.0;
	double deadPercent = 0.0;
	std::vector<DeadRun> deadRuns;  // longest first
	int backAndForth = 0;
	int longestFirstPersonRun = 0;
	int rigJumps = 0;
	int kills = 0;
	int shownKills = 0;
	double shownKillsPercent = 0.0;
	std::vector<KindCount> kinds;  // most common first, ties in order of appearance
};

// Throws LabError for a single cut: its length cannot be measured.
Metrics ComputeMetrics(const MetricsInput &input);

// The script's output, each line ending in a newline.
std::string FormatMetrics(const Metrics &metrics);

// The same numbers as a JSON object.
yyjson_mut_val *MetricsJson(yyjson_mut_doc *doc, const Metrics &metrics);

}  // namespace lab
