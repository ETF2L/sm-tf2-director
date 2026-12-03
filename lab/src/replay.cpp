// Copyright 2026 ETF2L Contributors, Dave
#include "lab/replay.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>

#include "director/replay.h"
#include "lab/error.h"
#include "yyjson.h"

namespace lab {

namespace {

#ifndef DIRECTOR_GAME_DEFAULT
#error "the build defines DIRECTOR_GAME_DEFAULT (see CMakeLists.txt)"
#endif
// The game directory the build names, empty when it names none.
constexpr const char *kBuildGameDirectory = DIRECTOR_GAME_DEFAULT;

// What separates the directories of DIRECTOR_MAPS: as in PATH, a semicolon
// on Windows, whose paths contain colons, and a colon elsewhere.
#ifdef _WIN32
constexpr char kMapDirectorySeparator = ';';
#else
constexpr char kMapDirectorySeparator = ':';
#endif

// An environment variable's value, empty when it is not set.
std::string Environment(const char *name) {
	const char *value = std::getenv(name);
	return value == nullptr ? std::string() : std::string(value);
}

double SecondsSince(std::chrono::steady_clock::time_point start) {
	return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

}  // namespace

std::string DefaultGameDirectory() {
	std::string configured = Environment("DIRECTOR_GAME");
	return configured.empty() ? kBuildGameDirectory : configured;
}

std::vector<std::string> MapDirectories(const std::string &gameDirectory) {
	std::string list = Environment("DIRECTOR_MAPS");
	if (list.empty() && gameDirectory.empty()) {
		return {};
	}
	if (list.empty()) {
		return {gameDirectory + "/maps"};
	}
	std::vector<std::string> directories;
	size_t start = 0;
	while (start <= list.size()) {
		size_t separator = list.find(kMapDirectorySeparator, start);
		std::string directory =
		    list.substr(start, separator == std::string::npos ? std::string::npos : separator - start);
		if (!directory.empty()) {
			directories.push_back(directory);
		}
		if (separator == std::string::npos) {
			break;
		}
		start = separator + 1;
	}
	return directories;
}

std::string TimelineMap(const std::string &timelinePath) {
	std::ifstream file(timelinePath);
	if (!file) {
		throw LabError("cannot read " + timelinePath);
	}
	std::string line;
	while (std::getline(file, line)) {
		if (line.find("\"recording\"") == std::string::npos) {
			continue;
		}
		yyjson_doc *document = yyjson_read(line.data(), line.size(), 0);
		if (document == nullptr) {
			continue;
		}
		yyjson_val *map = yyjson_obj_get(yyjson_doc_get_root(document), "map");
		std::string name = yyjson_is_str(map) ? yyjson_get_str(map) : "";
		yyjson_doc_free(document);
		return name;
	}
	if (file.bad() || !file.eof()) {
		throw LabError("cannot read " + timelinePath);
	}
	return "";
}

std::string FindTimelineMapFile(const std::string &timelinePath, const std::string &gameDirectory) {
	std::string name = TimelineMap(timelinePath);
	if (name.empty()) {
		throw LabError(timelinePath + " has no recording line naming its map; give --map");
	}
	std::vector<std::string> directories = MapDirectories(gameDirectory);
	if (directories.empty()) {
		throw LabError(timelinePath + ": no directory to find " + name +
		               ".bsp in; give --game or --map, or set DIRECTOR_GAME or DIRECTOR_MAPS");
	}
	director::bsp::Result<std::string> found = director::bsp::FindMapFile(name, directories);
	if (!found) {
		throw LabError(timelinePath + ": " + found.error + "; set DIRECTOR_MAPS, give --game or --map");
	}
	return *found.value;
}

std::string MissingModelWarning(const std::string &mapPath, const director::bsp::PropStats &stats,
                                const std::string &gameDirectory) {
	if (stats.missingModel == 0) {
		return "";
	}
	std::string searched = gameDirectory.empty() ? "the game directory above the map's directory"
	                                             : "the game directory " + gameDirectory;
	return "warning: " + mapPath + ": the models of " + std::to_string(stats.missingModel) +
	       " solid static props are neither in the map nor in " + searched +
	       " (or hl2 next to it), so traces miss them; give --game or set DIRECTOR_GAME";
}

std::shared_ptr<const director::bsp::Map> LoadMap(const std::string &path, bool props,
                                                  const std::string &gameDirectory) {
	director::bsp::LoadOptions loadOptions;
	loadOptions.staticProps = props;
	loadOptions.gameDirectory = gameDirectory;
	director::bsp::Result<director::bsp::Map> map = director::bsp::Map::Load(path, loadOptions);
	if (!map) {
		throw LabError(path + ": " + map.error);
	}
	std::string warning = MissingModelWarning(path, map.value->GetPropStats(), gameDirectory);
	if (!warning.empty()) {
		std::fprintf(stderr, "%s\n", warning.c_str());
	}
	return std::shared_ptr<const director::bsp::Map>(std::move(map.value));
}

ReplayResult RunReplay(const ReplayOptions &options) {
	ReplayResult result;
	auto started = std::chrono::steady_clock::now();

	result.mapPath =
	    options.mapPath.empty() ? FindTimelineMapFile(options.timelinePath, options.gameDirectory) : options.mapPath;
	result.map = LoadMap(result.mapPath, options.props, options.gameDirectory);
	const director::World &world = result.map->GetWorld();

	director::Director director(result.map->Info(), options.settings);
	if (!director.LoadTimeline(options.timelinePath, result.info)) {
		throw LabError("cannot read " + options.timelinePath);
	}
	if (!director::IsReplayableSpan(result.info, director.TickInterval())) {
		throw LabError(options.timelinePath + " spans ticks " + std::to_string(result.info.firstTick) + " to " +
		               std::to_string(result.info.lastTick) + ", more than a replay steps through (" +
		               std::to_string(static_cast<int>(director::kMaxReplaySeconds)) + " seconds)");
	}
	if (!options.outputPath.empty() && !director.Log().OpenAt(options.outputPath)) {
		throw LabError("cannot write " + options.outputPath);
	}
	result.loadSeconds = SecondsSince(started);

	// StepReplayRigs: from the first to the last recorded tick, every
	// kReplayRigStepTicks, the rig lines written whenever the rigs sampled.
	auto rigging = std::chrono::steady_clock::now();
	float dt = static_cast<float>(director::kReplayRigStepTicks) * director.TickInterval();
	// The tick counts in 64 bits, so the last step past lastTick cannot overflow.
	for (int64_t step = result.info.firstTick; step <= result.info.lastTick; step += director::kReplayRigStepTicks) {
		int tick = static_cast<int>(step);
		if (director.StepRigs(tick, dt, world)) {
			result.rigSamples++;
			if (director.Log().IsOpen()) {
				director.Log().WriteRigs(director.GetRigs(), tick);
			}
		}
	}
	result.rigSeconds = SecondsSince(rigging);

	auto directing = std::chrono::steady_clock::now();
	result.cuts = director.DirectReplay(result.info.firstTick, result.info.lastTick, world);
	result.directSeconds = SecondsSince(directing);
	director.Log().Close();
	if (director.Log().Failed()) {
		throw LabError("cannot write all of " + options.outputPath);
	}
	if (options.settings.plannedRigs) {
		const director::PlannedRigs &planned = director.GetPlannedRigs();
		result.hasPlanCost = true;
		result.planCost.traceBudget = planned.Tuning().stepTraceBudget;
		result.planCost.traces = planned.Traces().Stats();
		result.planCost.budget = planned.BudgetStats();
		result.planCost.stoppedSearches = planned.Space().StoppedSearches();
	}
	return result;
}

}  // namespace lab
