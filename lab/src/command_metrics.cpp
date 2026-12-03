// Copyright 2026 ETF2L Contributors, Dave
//
// tf2-director metrics: what irritates viewers in a cut.
#include <cstdio>

#include "lab/args.h"
#include "lab/commands.h"
#include "lab/error.h"
#include "lab/json_text.h"
#include "lab/log_file.h"
#include "lab/metrics.h"

namespace lab {

namespace {

int RunMetrics(const std::vector<std::string> &words) {
	Args args = Args::Parse(words, {{"json"}, {}, {}});
	const std::vector<std::string> &paths = args.Positional();
	if (paths.empty() || paths.size() > 2) {
		throw LabError("metrics takes LOG [TIMELINE] (see tf2-director metrics --help)");
	}
	std::vector<LogFile> files;
	for (const std::string &path : paths) {
		files.push_back(ReadLogFile(path));
	}
	std::vector<const LogFile *> filePointers;
	for (const LogFile &file : files) {
		filePointers.push_back(&file);
	}
	std::string warning = MissingTimelineWarning(filePointers, paths[0], "give the TIMELINE it was made from");
	if (!warning.empty()) {
		std::fprintf(stderr, "%s\n", warning.c_str());
	}
	Metrics metrics = ComputeMetrics(MetricsInputOf(filePointers));
	if (!args.Has("json")) {
		std::fputs(FormatMetrics(metrics).c_str(), stdout);
		return 0;
	}
	JsonDocument doc;
	yyjson_mut_doc_set_root(doc.Get(), MetricsJson(doc.Get(), metrics));
	std::printf("%s\n", JsonText(doc.Get(), true).c_str());
	return 0;
}

}  // namespace

extern const Command kMetricsCommand = {
    "metrics",
    "measures what irritates viewers in a cut",
    "usage: tf2-director metrics LOG [TIMELINE] [--json]\n"
    "\n"
    "Measures a cut as etf2l-director's former shot-metrics.py did, with the same\n"
    "output: cuts per minute, shot lengths, time on dead players, back and forth\n"
    "between the same players, rig shots across a rig jump or lost view, long runs\n"
    "of first person and how many kills were framed.\n"
    "\n"
    "LOG is a timeline log (live shots) or a replay output (.replay.jsonl); its\n"
    "shots and rigs are measured. TIMELINE adds the samples and facts of the\n"
    "timeline a replay output was made from; without them the time on dead players\n"
    "reads zero and the kills framed are left out, with a warning on stderr.\n"
    "\n"
    "  --json   the same numbers as JSON\n",
    RunMetrics,
};

}  // namespace lab
