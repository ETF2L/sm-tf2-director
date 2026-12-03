// Copyright 2026 ETF2L Contributors, Dave
//
// tf2-director replay: `sm_etf2l_director replay` without a game server.
#include <cstdio>

#include "lab/args.h"
#include "lab/commands.h"
#include "lab/error.h"
#include "lab/replay.h"

namespace lab {

namespace {

int RunReplayCommand(const std::vector<std::string> &words) {
	Args args = Args::Parse(words, {{"quiet", "no-props", "causal"},
	                                {"map", "game", "output"},
	                                {{"o", "output"}, {"q", "quiet"}}});
	if (args.Positional().size() != 1) {
		throw LabError("replay takes one TIMELINE (see tf2-director replay --help)");
	}
	ReplayOptions options;
	options.timelinePath = args.Positional()[0];
	options.mapPath = args.Value("map").value_or("");
	options.props = !args.Has("no-props");
	options.gameDirectory = args.Value("game").value_or(DefaultGameDirectory());
	options.settings.plannedRigs = !args.Has("causal");
	options.outputPath = args.Value("output").value_or(options.timelinePath + ".lab.jsonl");
	ReplayResult result = RunReplay(options);
	if (!args.Has("quiet")) {
		std::printf("replayed ticks %d-%d of %s on %s (%d facts, %d samples, %d objective samples): %d cuts, %d rig "
		            "samples, written to %s\n",
		            result.info.firstTick, result.info.lastTick, options.timelinePath.c_str(), result.mapPath.c_str(),
		            result.info.facts, result.info.samples, result.info.objectives, result.cuts, result.rigSamples,
		            options.outputPath.c_str());
		if (result.info.skippedLines > 0 || result.info.ignoredValues > 0) {
			std::printf("%d lines skipped for a tick out of range, %d values out of range ignored\n",
			            result.info.skippedLines, result.info.ignoredValues);
		}
		std::printf("load %.2fs, rigs %.2fs, policy %.2fs\n", result.loadSeconds, result.rigSeconds,
		            result.directSeconds);
		if (result.hasPlanCost) {
			const PlanCost &cost = result.planCost;
			std::printf("planned rigs: %ld traces, %ld more answered from the memo; at most %d in a director step "
			            "(budget %d), %ld steps at the budget\n",
			            cost.traces.passedTraces, cost.traces.answeredTraces, cost.traces.maxStepTraces,
			            cost.traceBudget, cost.traces.stepsAtBudget);
		}
	}
	return 0;
}

}  // namespace

const Command kReplayCommand = {
    "replay",
    "replays a timeline through the library's rigs and policy, as the plugin's replay command",
    "usage: tf2-director replay TIMELINE [--map MAP.bsp] [--game DIR] [-o OUT.jsonl] [-q] [--no-props] [--causal]\n"
    "\n"
    "Steps the camera rigs over the timeline's samples, then runs the cut policy at\n"
    "the director's cadence, and writes the rig and shot lines in the plugin's\n"
    "replay format (default output: TIMELINE.lab.jsonl). The map is found by the\n"
    "timeline's map name in DIRECTOR_MAPS (directories separated by colons,\n"
    "semicolons on Windows; default the game directory's maps/) unless --map\n"
    "names the .bsp.\n"
    "\n"
    "--game names the tf directory of the TF2 installation whose models the\n"
    "map's static props are read from, with hl2/ next to it (default\n"
    "DIRECTOR_GAME, else the TF2 client's); props whose model is found nowhere\n"
    "are left out of the traces with a warning on stderr.\n"
    "\n"
    "Rig shots go on the planned rigs (Settings::plannedRigs): their poses,\n"
    "planned at the broadcast tick, are written as rig lines of the rigs 103\n"
    "(follow) to 108 (push) every 4 ticks while they are on air. --causal keeps\n"
    "them on the causal rigs, as the SourcePawn director.\n",
    RunReplayCommand,
};

}  // namespace lab
