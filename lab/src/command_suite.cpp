// Copyright 2026 ETF2L Contributors, Dave
//
// tf2-director suite: every recorded match replayed at once.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "lab/args.h"
#include "lab/commands.h"
#include "lab/error.h"
#include "lab/suite.h"

namespace lab {

namespace {

constexpr int kMaxJobs = 1024;

// --jobs: a whole number of threads, 0 (as many as the machine has cores)
// without it.
int JobsOption(const Args &args) {
	double jobs = args.Number("jobs", 0.0);
	if (args.Value("jobs") && !(jobs >= 1.0 && jobs <= kMaxJobs && jobs == std::floor(jobs))) {
		throw LabError("--jobs needs a whole number of 1 to " + std::to_string(kMaxJobs) + ", not " +
		               *args.Value("jobs"));
	}
	return static_cast<int>(jobs);
}

int RunSuiteCommand(const std::vector<std::string> &words) {
	Args args = Args::Parse(words, {{"no-props", "causal"},
	                                {"out", "jobs", "baseline", "save", "speed", "turn", "game"},
	                                {{"j", "jobs"}, {"b", "baseline"}}});
	if (args.Positional().size() > 1) {
		throw LabError("suite takes at most one DIRECTORY (see tf2-director suite --help)");
	}
	SuiteOptions options;
	options.planned = !args.Has("causal");
	options.directory = args.Positional().empty() ? DefaultSuiteDirectory(options.planned) : args.Positional()[0];
	if (args.Positional().empty() && !std::filesystem::is_directory(options.directory)) {
		throw LabError("the default suite directory " + options.directory +
		               " does not exist; give DIRECTORY or set DIRECTOR_SUITE");
	}
	options.outputDirectory = args.Value("out").value_or("suite-out");
	options.props = !args.Has("no-props");
	options.gameDirectory = args.Value("game").value_or(DefaultGameDirectory());
	options.jobs = JobsOption(args);
	options.limits.speed = args.Number("speed", options.limits.speed);
	options.limits.turn = args.Number("turn", options.limits.turn);

	std::vector<SuiteRow> baseline;
	bool hasBaseline = false;
	if (args.Value("baseline")) {
		baseline = ReadSuiteJson(*args.Value("baseline"));
		hasBaseline = true;
	}
	std::vector<SuiteRow> rows = RunSuite(options);
	std::fputs(FormatSuite(rows, hasBaseline ? &baseline : nullptr, options.limits).c_str(), stdout);
	if (args.Value("save")) {
		std::ofstream file(*args.Value("save"));
		file << SuiteJson(rows);
		if (!file) {
			throw LabError("cannot write " + *args.Value("save"));
		}
	}
	for (const SuiteRow &row : rows) {
		if (!row.error.empty()) {
			return 1;
		}
	}
	return 0;
}

}  // namespace

const Command kSuiteCommand = {
    "suite",
    "replays every recorded match of a directory at once and measures the cuts",
    "usage: tf2-director suite [DIRECTORY] [--out DIR] [-j JOBS] [-b BASELINE.json] [--save RESULT.json]\n"
    "                          [--speed 600] [--turn 120] [--game DIR] [--no-props] [--causal]\n"
    "\n"
    "Replays every *.timeline.jsonl of DIRECTORY (default DIRECTOR_SUITE, else the\n"
    "golden matches of etf2l-director: golden-planned/, with --causal golden/) in\n"
    "parallel, writes each replay to --out\n"
    "(default suite-out/), and prints per match the viewer metrics of the cut and,\n"
    "where the plugin's replay (*.timeline.jsonl.replay.jsonl) lies next to the\n"
    "timeline, how many shots are identical to it and on how much air time both\n"
    "show the same. A second table measures the rigs on air (tf2-director rigs,\n"
    "with the replay's map): the time rig shots are on air, the 95th percentile\n"
    "of camera speed and turn rate, the seconds over --speed or --turn, with the\n"
    "camera inside solid or its path blocked, with the subject hidden, and the\n"
    "rig jumps on air. --save keeps the numbers; --baseline prints each change\n"
    "against such a saved run. --no-props leaves the maps' static props out of the\n"
    "traces (the plugin's traces in the game hit them). --game names the tf\n"
    "directory of the maps and the props' models, --causal replays without the\n"
    "planned rigs, as the SourcePawn director (both see tf2-director replay\n"
    "--help).\n",
    RunSuiteCommand,
};

}  // namespace lab
