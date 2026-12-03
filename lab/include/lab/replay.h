// Copyright 2026 ETF2L Contributors, Dave
//
// The replay of a recorded timeline through the library, as the plugin's
// `sm_etf2l_director replay` does it: the rigs stepped over the samples first
// (their lines written as they sample), then the policy at the director's
// cadence (its shot lines). The output has the plugin's format.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "director/bsp/map.h"
#include "director/director.h"

namespace lab {

// The tf directory of the TF2 installation the maps' static prop models
// are read from (with hl2 next to it): DIRECTOR_GAME, else the build's
// DIRECTOR_GAME_DEFAULT, else empty. A command's --game takes its place. An
// empty game directory reads the models from the directory above the map's
// directory and finds no maps by name.
std::string DefaultGameDirectory();

// Where maps are looked for when a timeline names only its map: the
// directories of DIRECTOR_MAPS (separated by colons, semicolons on
// Windows), else the game directory's maps/; none without both.
std::vector<std::string> MapDirectories(const std::string &gameDirectory);

// The map a timeline log was recorded on, from its recording line; empty if
// it has none. Throws LabError when the log cannot be read.
std::string TimelineMap(const std::string &timelinePath);

// The .bsp of the map a timeline was recorded on, found in
// MapDirectories(gameDirectory); throws LabError when the timeline cannot be
// read, names no map, there is no directory to look in or it is not found.
std::string FindTimelineMapFile(const std::string &timelinePath, const std::string &gameDirectory);

// The warning LoadMap prints when solid static props lost their models,
// empty when none did.
std::string MissingModelWarning(const std::string &mapPath, const director::bsp::PropStats &stats,
                                const std::string &gameDirectory);

// Loads a map, with or without its static props, whose models are read from
// the map's pakfile and the game directory; prints MissingModelWarning to
// stderr. Throws LabError.
std::shared_ptr<const director::bsp::Map> LoadMap(const std::string &path, bool props,
                                                  const std::string &gameDirectory);

struct ReplayOptions {
	std::string timelinePath;
	std::string mapPath;      // empty: found by the timeline's map name
	std::string outputPath;   // empty: no output file
	bool props = true;        // static props in the world's traces
	std::string gameDirectory = DefaultGameDirectory();  // where the maps and props' models are found
	director::Settings settings;
};

// What the planned rigs cost a replay's director steps (Settings::plannedRigs):
// the traces that reached the world and the work the step budget left out.
struct PlanCost {
	int traceBudget = 0;  // PlanTuning::stepTraceBudget
	director::TraceMemoStats traces;
	director::PlanBudgetStats budget;
	long stoppedSearches = 0;  // route searches the step budget stopped
};

struct ReplayResult {
	director::ReplayInfo info;
	std::string mapPath;
	std::shared_ptr<const director::bsp::Map> map;  // the map the replay traced, for the rig metrics
	int cuts = 0;
	int rigSamples = 0;
	double loadSeconds = 0.0;
	double rigSeconds = 0.0;
	double directSeconds = 0.0;
	bool hasPlanCost = false;  // replayed with the planned rigs
	PlanCost planCost;
};

// Runs the replay; throws LabError when a file cannot be read or the
// timeline spans more than director::kMaxReplaySeconds.
ReplayResult RunReplay(const ReplayOptions &options);

}  // namespace lab
