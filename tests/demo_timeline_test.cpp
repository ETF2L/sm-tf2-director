// Copyright 2026 ETF2L Contributors, Dave
//
// tf2-director timeline against the Rust demo-timeline's golden timelines:
// the first two minutes of a demo with every event the plugin hooks and of
// one whose missing events are derived from the entities.
#include <cstdio>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "lab/demo_bake.h"
#include "lab/demo_timeline.h"
#include "test.h"
#include "test_data.h"

namespace {


std::vector<std::string> LinesOf(std::FILE *file) {
	std::vector<std::string> lines;
	std::rewind(file);
	std::string line;
	for (int c = std::fgetc(file); c != EOF; c = std::fgetc(file)) {
		if (c == '\n') {
			lines.push_back(line);
			line.clear();
			continue;
		}
		line.push_back(static_cast<char>(c));
	}
	return lines;
}

// The first two minutes of the match as the port writes them are the
// golden timeline's first lines.
void CheckFirstTwoMinutesOf(const std::string &match, bool derivesFacts) {
	std::string demoPath = test::DemosDirectory() + "demostf/" + match + ".dem";
	std::string goldenPath = test::GoldenDirectory() + match + ".timeline.jsonl";
	std::ifstream golden(goldenPath);
	if (!std::ifstream(demoPath) || !golden) {
		SKIP("a demo or its golden timeline is missing");
	}
	lab::TimelineOptions options;
	options.toSeconds = 120.0f;
	options.fileName = match + ".dem";
	std::unique_ptr<std::FILE, int (*)(std::FILE *)> out(std::tmpfile(), std::fclose);
	REQUIRE(out != nullptr);
	lab::TimelineSummary summary =
	    lab::WriteDemoTimeline(tfdemo::Bytes::take(lab::ReadBinaryFile(demoPath)), options, out.get());
	CHECK(summary.sources.jumps == !derivesFacts);
	CHECK(summary.sources.chargeDeployed == !derivesFacts);

	std::vector<std::string> written = LinesOf(out.get());
	REQUIRE(written.size() > 1000);
	std::string expected;
	for (size_t index = 0; index < written.size(); ++index) {
		REQUIRE(std::getline(golden, expected));
		if (written[index] != expected) {
			test::Fail(__FILE__, __LINE__,
			           "line " + std::to_string(index + 1) + " differs:\n    golden " + expected + "\n    port   " +
			               written[index]);
			return;
		}
	}
}

}  // namespace

TEST(TheTimelineOfADemoWithEveryEventIsTheRustTools) { CheckFirstTwoMinutesOf("1531289-cp_process_f12", false); }

TEST(TheTimelineOfADemoWithDerivedFactsIsTheRustTools) { CheckFirstTwoMinutesOf("1525243-cp_sunshine", true); }
