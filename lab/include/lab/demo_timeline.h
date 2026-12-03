// Copyright 2026 ETF2L Contributors, Dave
//
// The demo to timeline log conversion of `tf2-director timeline`: the
// timeline log the plugin writes live, made from a SourceTV demo, ticks
// being the demo's ticks and the delay 0. A quick first pass finds which of
// the plugin's events the demo carries, the second reads the entities and
// writes facts as they happen and a sample of the objective and every player
// each interval, all in tick order, within the chosen part of the demo.
//
// A C++ port of etf2l-director's Rust tool demo-timeline on libtfdemo; on
// the recorded matches its output is the Rust tool's, byte for byte.
#pragma once

#include <cstdint>
#include <cstdio>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "lab/timeline_demo.h"
#include "lab/timeline_facts.h"
#include "tfdemo/bitstream.hpp"

namespace lab {

// What to convert. At least one tick between samples, seconds not negative
// and the range not reversed: WriteDemoTimeline throws LabError otherwise.
struct TimelineOptions {
	int intervalTicks = 33;  // ticks between two samples, 0.5 s at 66 ticks
	// Seconds after the demo's first tick to start and stop writing at.
	std::optional<float> fromSeconds;
	std::optional<float> toSeconds;
	std::string fileName;  // the demo's file name for the recording line
};

struct TimelineSummary {
	std::string map;
	float tickInterval = 0.0f;
	int firstTick = 0;
	int lastTick = 0;
	std::map<TimelineFactKind, int> facts;
	int samples = 0;
	int objectives = 0;
	EventSources sources;
	std::vector<RosterPlayer> players;
};

// Writes the demo's timeline log to `out`, one line each. Throws LabError
// when nothing lies in the chosen range or the output cannot be written.
TimelineSummary WriteDemoTimeline(const tfdemo::Bytes &demo, const TimelineOptions &options, std::FILE *out);

}  // namespace lab
