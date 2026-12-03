// Copyright 2026 ETF2L Contributors, Dave
//
// tf2-director timeline: the plugin's timeline log of a SourceTV demo.
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>

#include "lab/args.h"
#include "lab/commands.h"
#include "lab/demo_bake.h"
#include "lab/demo_timeline.h"
#include "lab/error.h"

namespace lab {

namespace {

constexpr const char *kTimelineSuffix = ".timeline.jsonl";

// DEMO without .dem, plus .timeline.jsonl, in the demo's directory, as the
// plugin names its log next to the demo.
std::string DefaultOutput(const std::filesystem::path &demo) {
	std::string stem = demo.filename().string();
	if (stem.size() > 4 && stem.compare(stem.size() - 4, 4, ".dem") == 0) {
		stem.resize(stem.size() - 4);
	}
	return (demo.parent_path() / (stem + kTimelineSuffix)).string();
}

std::optional<float> SecondsOption(const Args &args, const std::string &name) {
	std::optional<std::string> text = args.Value(name);
	if (!text) {
		return std::nullopt;
	}
	char *end = nullptr;
	const float seconds = std::strtof(text->c_str(), &end);
	if (text->empty() || *end != '\0') {
		throw LabError("--" + name + " " + *text + " is not a number of seconds");
	}
	if (!std::isfinite(seconds) || seconds < 0.0f) {
		throw LabError("--" + name + " " + *text + " is not zero or more seconds");
	}
	return seconds;
}

int IntervalOption(const Args &args) {
	std::optional<std::string> text = args.Value("interval-ticks");
	if (!text) {
		return 33;
	}
	char *end = nullptr;
	errno = 0;
	const long ticks = std::strtol(text->c_str(), &end, 10);
	if (text->empty() || *end != '\0' || errno != 0 || ticks < 1 || ticks > 1000000) {
		throw LabError("--interval-ticks needs a number of ticks of 1 or more, not " + *text);
	}
	return static_cast<int>(ticks);
}

void PrintSummary(const TimelineSummary &summary, const std::string &output) {
	const int ticks = summary.lastTick - summary.firstTick;
	std::fprintf(stderr, "map:      %s\n", summary.map.c_str());
	std::fprintf(stderr, "ticks:    %d to %d (%d ticks, %.0f s, interval %.6f)\n", summary.firstTick,
	             summary.lastTick, ticks, static_cast<double>(static_cast<float>(ticks) * summary.tickInterval),
	             static_cast<double>(summary.tickInterval));
	std::string facts;
	for (const auto &[kind, count] : summary.facts) {
		facts += (facts.empty() ? "" : ", ") + std::string(TimelineFactKindName(kind)) + " " + std::to_string(count);
	}
	std::fprintf(stderr, "facts:    %s\n", facts.c_str());
	std::fprintf(stderr, "samples:  %d players, %d objective\n", summary.samples, summary.objectives);
	auto from = [](bool hasEvent) { return hasEvent ? "events" : "derived"; };
	const EventSources &sources = summary.sources;
	std::fprintf(stderr, "sources:  uber_deploy %s, medic_death %s, cap_start %s, round_active %s, jump %s\n",
	             from(sources.chargeDeployed), from(sources.medicDeath), from(sources.startCapture),
	             from(sources.roundActive), from(sources.jumps));
	std::fprintf(stderr, "players:  %zu\n", summary.players.size());
	for (const RosterPlayer &player : summary.players) {
		std::fprintf(stderr, "  client %2d  user %4d  %s\n", player.client, player.userId, player.name.c_str());
	}
	std::fprintf(stderr, "written:  %s\n", output.c_str());
}

int RunTimeline(const std::vector<std::string> &words) {
	Args args = Args::Parse(words, {{"quiet"},
	                                {"output", "interval-ticks", "from-seconds", "to-seconds"},
	                                {{"o", "output"}, {"q", "quiet"}}});
	if (args.Positional().size() != 1) {
		throw LabError("timeline takes one DEMO (see tf2-director timeline --help)");
	}
	const std::filesystem::path demoPath = args.Positional()[0];
	TimelineOptions options;
	options.intervalTicks = IntervalOption(args);
	options.fromSeconds = SecondsOption(args, "from-seconds");
	options.toSeconds = SecondsOption(args, "to-seconds");
	options.fileName = demoPath.filename().string();

	const std::string output = args.Value("output").value_or(DefaultOutput(demoPath));
	tfdemo::Bytes demo = tfdemo::Bytes::take(ReadBinaryFile(demoPath.string()));
	std::unique_ptr<std::FILE, int (*)(std::FILE *)> file(std::fopen(output.c_str(), "wb"), std::fclose);
	if (!file) {
		throw LabError("cannot create " + output);
	}
	TimelineSummary summary = WriteDemoTimeline(demo, options, file.get());
	if (std::fclose(file.release()) != 0) {
		throw LabError("cannot write " + output);
	}
	if (!args.Has("quiet")) {
		PrintSummary(summary, output);
	}
	return 0;
}

}  // namespace

const Command kTimelineCommand = {
    "timeline",
    "writes the plugin's timeline log of a SourceTV demo, for replays of recorded matches",
    "usage: tf2-director timeline DEMO [-o OUT] [--interval-ticks N] [--from-seconds S] [--to-seconds S] [-q]\n"
    "\n"
    "Writes the timeline log the plugin writes live (facts, player samples and\n"
    "objective samples as JSON lines) of a SourceTV demo, ticks being the\n"
    "demo's ticks and the delay 0. Default output: DEMO without .dem plus\n"
    ".timeline.jsonl, next to the demo.\n"
    "\n"
    "Facts come from the demo's game events. A demo without\n"
    "player_chargedeployed, medic_death, teamplay_point_startcapture,\n"
    "teamplay_round_active or the jump events gets them derived from the\n"
    "entities: the charge release, medic deaths in player_death, the capping\n"
    "team, the round state, soldier and blast-jumping demoman self damage.\n"
    "Kill facts also carry crit.\n"
    "\n"
    "--interval-ticks  ticks between two player and objective samples (33, half a\n"
    "                  second at 66 ticks)\n"
    "--from-seconds    start writing this many seconds after the demo's first tick\n"
    "--to-seconds      stop writing this many seconds after the demo's first tick\n"
    "-q                no summary on stderr\n",
    RunTimeline,
};

}  // namespace lab
