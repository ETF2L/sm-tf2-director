// Copyright 2026 ETF2L Contributors, Dave
//
// tf2-director compare: two replay outputs of the same timeline side by side.
#include <cstdio>
#include <memory>
#include <optional>

#include "lab/args.h"
#include "lab/commands.h"
#include "lab/compare.h"
#include "lab/error.h"
#include "lab/json_text.h"
#include "lab/log_file.h"
#include "lab/metrics.h"
#include "lab/replay.h"

namespace lab {

namespace {

int RunCompare(const std::vector<std::string> &words) {
	Args args =
	    Args::Parse(words, {{"json", "no-props", "no-traces"}, {"timeline", "map", "game", "speed", "turn"}, {}});
	if (args.Positional().size() != 2) {
		throw LabError("compare takes A B (see tf2-director compare --help)");
	}
	LogFile a = ReadLogFile(args.Positional()[0]);
	LogFile b = ReadLogFile(args.Positional()[1]);
	std::optional<LogFile> timeline;
	if (std::optional<std::string> path = args.Value("timeline")) {
		timeline = ReadLogFile(*path);
	}
	for (const LogFile *side : {&a, &b}) {
		std::vector<const LogFile *> files = {side};
		if (timeline) {
			files.push_back(&*timeline);
		}
		std::string warning = MissingTimelineWarning(files, side->path, "give --timeline");
		if (!warning.empty()) {
			std::fprintf(stderr, "%s\n", warning.c_str());
		}
	}
	RigMetricsOptions rigOptions;
	rigOptions.limits.speed = args.Number("speed", rigOptions.limits.speed);
	rigOptions.limits.turn = args.Number("turn", rigOptions.limits.turn);
	std::string gameDirectory = args.Value("game").value_or(DefaultGameDirectory());
	std::string mapPath = args.Value("map").value_or("");
	if (mapPath.empty() && timeline && !args.Has("no-traces")) {
		mapPath = FindTimelineMapFile(timeline->path, gameDirectory);
	}
	std::shared_ptr<const director::bsp::Map> map;
	if (!mapPath.empty()) {
		map = LoadMap(mapPath, !args.Has("no-props"), gameDirectory);
		rigOptions.world = &map->GetWorld();
	}
	Comparison comparison = CompareReplays(a, b, timeline ? &*timeline : nullptr, rigOptions);
	if (!args.Has("json")) {
		std::fputs(FormatComparison(comparison).c_str(), stdout);
		return 0;
	}
	JsonDocument doc;
	yyjson_mut_doc_set_root(doc.Get(), ComparisonJson(doc.Get(), comparison));
	std::printf("%s\n", JsonText(doc.Get(), true).c_str());
	return 0;
}

}  // namespace

extern const Command kCompareCommand = {
    "compare",
    "compares two replay outputs of the same timeline",
    "usage: tf2-director compare A B [--timeline T] [--map MAP.bsp] [--no-traces] [--speed 600] [--turn 120]\n"
    "                            [--game DIR] [--no-props] [--json]\n"
    "\n"
    "Compares two replay outputs (.replay.jsonl) of the same timeline, such as the\n"
    "plugin's and the library's.\n"
    "\n"
    "Shots are aligned by broadcast tick: the shots of each, how many are\n"
    "identical (same kind, target, target2, rig, camera and reason, duration\n"
    "within 0.01 s, score within 0.5), how many agree in kind and target, the\n"
    "first 10 broadcast ticks without the same shot in both, and the share of air\n"
    "time on which both show the same kind and target. A shot is on air from its\n"
    "broadcast tick for its duration, until the next shot starts.\n"
    "\n"
    "Rigs are compared per rig index at the ticks both sampled: origin and look\n"
    "distance (median, 95th percentile, maximum), how often usable and jumped\n"
    "agree, and the first ticks where the origins are over 32 units apart.\n"
    "\n"
    "Then both sides' metrics (tf2-director metrics) next to each other, and\n"
    "their rig metrics (tf2-director rigs), on air and of all rigs. The rig\n"
    "metrics trace through the map of --map, else the timeline's map (found as\n"
    "replay finds it); without either, or with --no-traces, they are untraced.\n"
    "\n"
    "  --timeline T   the timeline both were made from: its tick interval\n"
    "                 (0.015 without), and the samples and facts of the metrics;\n"
    "                 without it, a side that holds neither gets a warning on\n"
    "                 stderr\n"
    "  --map MAP.bsp  the map the rig metrics trace through\n"
    "  --game DIR     the tf directory of the maps and the props' models, as for\n"
    "                 replay\n"
    "  --no-traces    no traces, without looking for the timeline's map\n"
    "  --speed U      the rig speed limit in units per second (default 600)\n"
    "  --turn D       the rig turn limit in degrees per second (default 120)\n"
    "  --no-props     traces without the map's static props\n"
    "  --json         the same as JSON\n",
    RunCompare,
};

}  // namespace lab
