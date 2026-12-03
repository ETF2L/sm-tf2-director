// Copyright 2026 ETF2L Contributors, Dave
//
// The commands of tf2-director. Each lives in its own command_*.cpp; main.cpp
// lists them in kCommands and dispatches to them.
#pragma once

#include <string>
#include <vector>

namespace lab {

struct Command {
	const char *name;
	const char *summary;  // one line for `tf2-director help`
	const char *usage;    // the text of `tf2-director NAME --help`
	// Runs with the words after the command's name; throws LabError.
	int (*run)(const std::vector<std::string> &words);
};

extern const Command kMetricsCommand;
extern const Command kCompareCommand;
extern const Command kViewCommand;
extern const Command kReplayCommand;
extern const Command kSuiteCommand;
extern const Command kRigsCommand;
extern const Command kBakeCommand;
extern const Command kTimelineCommand;

}  // namespace lab
