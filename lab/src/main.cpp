// Copyright 2026 ETF2L Contributors, Dave
//
// tf2-director: runs the director library offline on the plugin's logs and
// on SourceTV demos.
#include <cstdio>
#include <exception>
#include <string>
#include <vector>

#include "lab/commands.h"

namespace {

const lab::Command *const kCommands[] = {&lab::kTimelineCommand, &lab::kReplayCommand, &lab::kSuiteCommand,
                                         &lab::kMetricsCommand,  &lab::kRigsCommand,   &lab::kCompareCommand,
                                         &lab::kViewCommand,     &lab::kBakeCommand};

const lab::Command *FindCommand(const std::string &name) {
	for (const lab::Command *command : kCommands) {
		if (name == command->name) {
			return command;
		}
	}
	return nullptr;
}

void PrintHelp() {
	std::printf("usage: tf2-director COMMAND [ARGS]\n\ncommands:\n");
	for (const lab::Command *command : kCommands) {
		std::printf("  %-10s %s\n", command->name, command->summary);
	}
	std::printf("  %-10s %s\n", "help", "lists the commands, or tells one: help COMMAND");
	std::printf("\nEvery command takes --help.\n");
}

bool AsksForHelp(const std::vector<std::string> &words) {
	for (const std::string &word : words) {
		if (word == "--help" || word == "-h") {
			return true;
		}
	}
	return false;
}

int Run(const std::vector<std::string> &arguments) {
	if (arguments.empty() || arguments[0] == "help" || arguments[0] == "--help" || arguments[0] == "-h") {
		if (arguments.size() < 2) {
			PrintHelp();
			return 0;
		}
		const lab::Command *command = FindCommand(arguments[1]);
		if (!command) {
			std::fprintf(stderr, "tf2-director: unknown command %s\n", arguments[1].c_str());
			return 1;
		}
		std::fputs(command->usage, stdout);
		return 0;
	}
	const lab::Command *command = FindCommand(arguments[0]);
	if (!command) {
		std::fprintf(stderr, "tf2-director: unknown command %s (see tf2-director help)\n", arguments[0].c_str());
		return 1;
	}
	std::vector<std::string> words(arguments.begin() + 1, arguments.end());
	if (AsksForHelp(words)) {
		std::fputs(command->usage, stdout);
		return 0;
	}
	return command->run(words);
}

}  // namespace

int main(int argc, char **argv) {
	try {
		return Run(std::vector<std::string>(argv + 1, argv + argc));
	} catch (const std::exception &error) {
		std::fprintf(stderr, "tf2-director: %s\n", error.what());
		return 1;
	}
}
