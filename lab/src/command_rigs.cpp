// Copyright 2026 ETF2L Contributors, Dave
//
// tf2-director rigs: how the camera rigs of a replay output move.
#include <cstdio>
#include <memory>

#include "lab/args.h"
#include "lab/commands.h"
#include "lab/error.h"
#include "lab/json_text.h"
#include "lab/log_file.h"
#include "lab/replay.h"
#include "lab/rig_metrics.h"

namespace lab {

namespace {

int RunRigs(const std::vector<std::string> &words) {
	Args args = Args::Parse(words, {{"json", "no-props"}, {"map", "game", "speed", "turn"}, {}});
	if (args.Positional().size() != 2) {
		throw LabError("rigs takes REPLAY TIMELINE (see tf2-director rigs --help)");
	}
	const std::string &replayPath = args.Positional()[0], &timelinePath = args.Positional()[1];
	RigMetricsOptions options;
	options.limits.speed = args.Number("speed", options.limits.speed);
	options.limits.turn = args.Number("turn", options.limits.turn);
	std::string gameDirectory = args.Value("game").value_or(DefaultGameDirectory());
	std::string mapPath = args.Value("map").value_or("");
	if (mapPath.empty()) {
		mapPath = FindTimelineMapFile(timelinePath, gameDirectory);
	}
	std::shared_ptr<const director::bsp::Map> map = LoadMap(mapPath, !args.Has("no-props"), gameDirectory);
	options.world = &map->GetWorld();

	LogFile replay = ReadLogFile(replayPath);
	LogFile timeline = ReadLogFile(timelinePath);
	RigMetrics metrics = ComputeRigMetrics(RigMetricsInputOf(replay, &timeline), options);
	if (!args.Has("json")) {
		std::printf("%s on %s\n", replayPath.c_str(), mapPath.c_str());
		std::fputs(FormatRigMetrics(metrics).c_str(), stdout);
		return 0;
	}
	JsonDocument doc;
	yyjson_mut_doc_set_root(doc.Get(), RigMetricsJson(doc.Get(), metrics));
	std::printf("%s\n", JsonText(doc.Get(), true).c_str());
	return 0;
}

}  // namespace

extern const Command kRigsCommand = {
    "rigs",
    "measures how the camera rigs of a replay output move",
    "usage: tf2-director rigs REPLAY TIMELINE [--map MAP.bsp] [--game DIR] [--speed 600] [--turn 120] [--no-props]\n"
    "                                         [--json]\n"
    "\n"
    "Measures the rig lines of REPLAY, for the rig on air (each rig shot's rig\n"
    "over the shot's air time) and for all rigs: camera and look point speed\n"
    "(median, 95th percentile, maximum), acceleration and the turn rate of the\n"
    "view (camera to look point), jumps by cause, and the stretches and time over\n"
    "the speed and turn limits. Every number is weighted by time, so any sampling\n"
    "interval works; a segment over 1.5 s or one ending in a jump is no motion.\n"
    "\n"
    "The on-air samples are traced through the map: the camera inside solid (a\n"
    "hull of 4 units, solid brushes), its path from the previous sample blocked,\n"
    "and the shot's subject (its eyes from TIMELINE's samples) hidden from the\n"
    "camera by a visible-mask ray. Each sample's state holds until the next one.\n"
    "\n"
    "  --map MAP.bsp   the map; default: found by TIMELINE's map name in\n"
    "                  DIRECTOR_MAPS, as replay finds it\n"
    "  --game DIR      the tf directory of the maps and the props' models, as\n"
    "                  for replay\n"
    "  --speed U       the speed limit in units per second (default 600)\n"
    "  --turn D        the turn limit in degrees per second (default 120)\n"
    "  --no-props      traces without the map's static props\n"
    "  --json          the same numbers as JSON\n",
    RunRigs,
};

}  // namespace lab
