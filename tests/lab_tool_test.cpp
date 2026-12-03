// Copyright 2026 ETF2L Contributors, Dave
//
// The parts of the tool tf2-director around the metrics: the log reader's
// ranges, map loading with a game directory, the suite's rows and saved
// runs, and the view page's embedded data.
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "bsp_bytes.h"
#include "lab/error.h"
#include "lab/log_file.h"
#include "lab/replay.h"
#include "lab/suite.h"
#include "lab/view_data.h"
#include "test.h"
#include "yyjson.h"

namespace {


bool Contains(const std::string &text, const std::string &part) { return text.find(part) != std::string::npos; }

// A directory of its own in the temporary directory, removed with the object.
class TemporaryDirectory {
public:
	explicit TemporaryDirectory(const std::string &name)
	    : path_(std::filesystem::temp_directory_path() / ("director-tests-" + name)) {
		std::filesystem::remove_all(path_);
		std::filesystem::create_directories(path_);
	}
	~TemporaryDirectory() {
		std::error_code error;
		std::filesystem::remove_all(path_, error);
	}
	const std::filesystem::path &Path() const { return path_; }

	std::string Write(const std::string &name, const std::string &content) const {
		std::filesystem::path path = path_ / name;
		std::filesystem::create_directories(path.parent_path());
		std::ofstream(path, std::ios::binary) << content;
		return path.string();
	}

private:
	std::filesystem::path path_;
};

// DIRECTOR_MAPS unset while the object lives, so maps are found in the game
// directory whatever the environment of the test run says.
class WithoutMapsVariable {
public:
	WithoutMapsVariable() {
		const char *value = std::getenv("DIRECTOR_MAPS");
		saved_ = value ? std::optional<std::string>(value) : std::nullopt;
		unsetenv("DIRECTOR_MAPS");
	}
	~WithoutMapsVariable() {
		if (saved_) {
			setenv("DIRECTOR_MAPS", saved_->c_str(), 1);
		}
	}

private:
	std::optional<std::string> saved_;
};

// The reader's error for a log of one line, "read" when it reads.
std::string ReadError(const std::string &line) {
	TemporaryDirectory directory("logline");
	try {
		lab::ReadLogFile(directory.Write("a.jsonl", line + "\n"));
	} catch (const lab::LabError &error) {
		return error.what();
	}
	return "read";
}

std::string SampleLine(const std::string &tick, const std::string &origin, int client = 2) {
	return "{\"type\":\"sample\",\"tick\":" + tick + ",\"client\":" + std::to_string(client) +
	       ",\"origin\":" + origin + ",\"health\":125,\"team\":2,\"class\":1,\"alive\":true,\"angles\":[0.0,90.0]}";
}

std::string RecordingLine(const std::string &tickInterval, const std::string &map) {
	return "{\"type\":\"recording\",\"tick\":100,\"delay\":0.0,\"tick_interval\":" + tickInterval + ",\"map\":\"" +
	       map + "\",\"file\":\"a.dem\"}";
}

}  // namespace

TEST(LabLogFilesHoldOnlyValuesInTheLibrarysRanges) {
	CHECK(ReadError(SampleLine("100", "[1.0,-2.0,65536.0]")) == "read");
	CHECK(Contains(ReadError(SampleLine("2147483648", "[0,0,0]")), "key tick is beyond the int range"));
	CHECK(Contains(ReadError(SampleLine("-1", "[0,0,0]")), "key tick is outside the ticks 0 to 1073741824"));
	CHECK(Contains(ReadError(SampleLine("100", "[0,1e300,0]")), "key origin lies beyond 65536 units"));
	CHECK(ReadError(RecordingLine("0.001", "a")) == "read");
	CHECK(Contains(ReadError(RecordingLine("0", "a")), "key tick_interval is outside the tick intervals"));
	CHECK(Contains(ReadError(RecordingLine("1e300", "a")), "key tick_interval is outside the tick intervals"));

	// Ticks computed from such values stay within an int.
	CHECK(lab::ClampedTick(1e300) == std::numeric_limits<int>::max());
	CHECK(lab::ClampedTick(-1e300) == std::numeric_limits<int>::min());
	CHECK(lab::ClampedTick(1234.9) == 1234);
}

TEST(LabMapsTakeTheirPropsFromTheGameDirectory) {
	std::string gameDirectory = lab::DefaultGameDirectory();
	std::string clientMap = gameDirectory + "/maps/cp_badlands.bsp";
	if (gameDirectory.empty() || !std::filesystem::exists(clientMap)) {
		SKIP("no game directory with cp_badlands");
	}
	// The client's map outside a tf/maps directory: the directory above it
	// holds no models.
	TemporaryDirectory directory("outside");
	std::filesystem::path outside = directory.Path() / "cp_badlands.bsp";
	std::filesystem::create_symlink(clientMap, outside);
	director::bsp::Result<director::bsp::Map> derived = director::bsp::Map::Load(outside.string());
	REQUIRE(derived);
	director::bsp::PropStats lost = derived.value->GetPropStats();
	CHECK(lost.missingModel > 0);
	CHECK(Contains(lab::MissingModelWarning(outside.string(), lost, "/elsewhere"),
	               "the models of " + std::to_string(lost.missingModel) + " solid static props"));

	std::shared_ptr<const director::bsp::Map> map = lab::LoadMap(outside.string(), true, gameDirectory);
	CHECK(map->GetPropStats().missingModel == 0);
	CHECK(map->GetPropStats().collisionModel > lost.collisionModel);
	CHECK(lab::MissingModelWarning(outside.string(), map->GetPropStats(), gameDirectory).empty());

	WithoutMapsVariable withoutMaps;
	CHECK(lab::MapDirectories("/games/tf") == std::vector<std::string>{"/games/tf/maps"});
	CHECK(lab::MapDirectories("").empty());
}

TEST(LabTimelineMapsNameWhyTheyCannotBeFound) {
	WithoutMapsVariable withoutMaps;
	TemporaryDirectory directory("timelinemap");
	auto errorOf = [](const std::string &timeline, const std::string &gameDirectory) -> std::string {
		try {
			lab::FindTimelineMapFile(timeline, gameDirectory);
		} catch (const lab::LabError &error) {
			return error.what();
		}
		return "found";
	};
	std::string missing = (directory.Path() / "missing.timeline.jsonl").string();
	CHECK(errorOf(missing, "/games/tf") == "cannot read " + missing);
	std::string mapless = directory.Write("mapless.timeline.jsonl", SampleLine("100", "[0,0,0]") + "\n");
	CHECK(Contains(errorOf(mapless, "/games/tf"), "has no recording line naming its map"));
	std::string named = directory.Write("named.timeline.jsonl", RecordingLine("0.015", "mini") + "\n");
	CHECK(Contains(errorOf(named, ""), "no directory to find mini.bsp in"));
}

TEST(LabSuiteKeepsAnyErrorOfAMatchInItsRow) {
	WithoutMapsVariable withoutMaps;
	TemporaryDirectory directory("suite");
	bsptest::Bytes map = bsptest::MinimalMap().Build();
	directory.Write("tf/maps/mini.bsp", std::string(map.begin(), map.end()));
	// A minute of two players walking and killing each other: the cuts the
	// metrics need.
	std::string lines = RecordingLine("0.015", "mini") + "\n";
	for (int tick = 100; tick < 4100; tick += 33) {
		for (int client : {2, 3}) {
			std::string origin = "[" + std::to_string(16 + tick / 33) + "," + std::to_string(client * 64) + ",0]";
			lines += SampleLine(std::to_string(tick), origin, client) + "\n";
		}
		if (tick % 990 == 100) {
			lines += "{\"type\":\"fact\",\"tick\":" + std::to_string(tick) + ",\"kind\":\"kill\",\"actor\":2," +
			         "\"affected\":3,\"amount\":0,\"point\":-1,\"team\":2,\"custom\":0}\n";
		}
	}
	std::string timeline = directory.Write("matches/a.timeline.jsonl", lines);
	// The plugin's replay next to it a symlink to itself: looking for it
	// throws std::filesystem::filesystem_error, no LabError, in the worker
	// thread, which once ended the whole process.
	std::filesystem::create_symlink(timeline + ".replay.jsonl", timeline + ".replay.jsonl");

	lab::SuiteOptions options;
	options.directory = (directory.Path() / "matches").string();
	options.outputDirectory = (directory.Path() / "out").string();
	options.gameDirectory = (directory.Path() / "tf").string();
	options.jobs = 1;
	std::vector<lab::SuiteRow> rows = lab::RunSuite(options);
	REQUIRE(rows.size() == 1);
	CHECK(rows[0].match == "a");
	CHECK(Contains(rows[0].error, "a.timeline.jsonl.replay.jsonl"));
}

TEST(LabSavedSuiteRunsKeepAnyMatchName) {
	lab::SuiteRow row;
	row.match = "a \"quoted\" back\\slash match";
	row.metrics.cutsPerMinute = 10.12345;
	row.metrics.rigJumps = 7;
	row.hasGolden = true;
	row.identicalPercent = 99.5;
	row.hasRigs = true;
	row.rigs.jumps = 3;
	lab::SuiteRow failed;
	failed.match = "b";
	failed.error = "cannot read b";
	TemporaryDirectory directory("suitejson");
	std::vector<lab::SuiteRow> rows = lab::ReadSuiteJson(directory.Write("run.json", lab::SuiteJson({row, failed})));
	REQUIRE(rows.size() == 2);
	CHECK(rows[0].match == row.match);
	CHECK(rows[0].error.empty());
	CHECK(rows[0].metrics.cutsPerMinute == 10.1235);
	CHECK(rows[0].metrics.rigJumps == 7);
	CHECK(rows[0].hasGolden && rows[0].identicalPercent == 99.5);
	CHECK(rows[0].hasRigs && rows[0].rigs.jumps == 3);
	CHECK(rows[1].match == "b" && rows[1].error == "failed");
}

TEST(LabSuiteMeansShowOneDecimal) {
	lab::SuiteRow row;
	row.match = "a";
	row.hasGolden = true;
	row.identicalPercent = 99.91;
	row.airAgreementPercent = 100.0;
	std::string table = lab::FormatSuite({row}, nullptr);
	size_t mean = table.find("\nmean ");
	REQUIRE(mean != std::string::npos);
	std::string meanRow = table.substr(mean + 1, table.find('\n', mean + 1) - mean - 1);
	CHECK(Contains(meanRow, " 99.9 "));
	CHECK(Contains(meanRow, " 100.0 "));
	CHECK(!Contains(meanRow, "99.91"));
}

TEST(LabViewDataCannotEndItsScriptElement) {
	const std::string text = "</script><!--<script>";
	std::string json = lab::EscapedForScript("{\"kind\":\"" + text + "\"}");
	CHECK(json.find('<') == std::string::npos);
	yyjson_doc *document = yyjson_read(json.data(), json.size(), 0);
	REQUIRE(document != nullptr);
	yyjson_val *kind = yyjson_obj_get(yyjson_doc_get_root(document), "kind");
	CHECK(yyjson_is_str(kind) && std::string(yyjson_get_str(kind)) == text);
	yyjson_doc_free(document);
}
