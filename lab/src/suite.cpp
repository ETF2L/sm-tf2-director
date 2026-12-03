// Copyright 2026 ETF2L Contributors, Dave
#include "lab/suite.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <mutex>
#include <sstream>
#include <thread>

#include "lab/compare.h"
#include "lab/error.h"
#include "lab/json_text.h"
#include "lab/log_file.h"
#include "lab/replay.h"
#include "yyjson.h"

namespace lab {

namespace {

constexpr const char *kTimelineSuffix = ".timeline.jsonl";
// The golden matches' directories, which CMake derives from the source tree
// (etf2l-director next to this repository's directory).
#if !defined(DIRECTOR_GOLDEN_DIRECTORY) || !defined(DIRECTOR_GOLDEN_PLANNED_DIRECTORY)
#error "the build defines DIRECTOR_GOLDEN_DIRECTORY and DIRECTOR_GOLDEN_PLANNED_DIRECTORY (see CMakeLists.txt)"
#endif
constexpr const char *kGoldenDirectory = DIRECTOR_GOLDEN_DIRECTORY;
constexpr const char *kGoldenPlannedDirectory = DIRECTOR_GOLDEN_PLANNED_DIRECTORY;

bool EndsWith(const std::string &text, const std::string &suffix) {
	return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::vector<std::string> FindTimelines(const std::string &directory) {
	std::vector<std::string> paths;
	std::error_code error;
	for (const auto &entry : std::filesystem::directory_iterator(directory, error)) {
		std::string path = entry.path().string();
		// The name first: what else lies there is not looked at.
		if (EndsWith(path, kTimelineSuffix) && entry.is_regular_file()) {
			paths.push_back(path);
		}
	}
	if (error) {
		throw LabError("cannot list " + directory + ": " + error.message());
	}
	std::sort(paths.begin(), paths.end());
	return paths;
}

SuiteRigColumns SuiteRigColumnsOf(const RigMetrics &metrics) {
	SuiteRigColumns columns;
	columns.airSeconds = metrics.airSeconds;
	columns.speedP95 = metrics.onAir.speed.p95;
	columns.turnP95 = metrics.onAir.turnRate.p95;
	columns.overSeconds = metrics.onAir.overEither.seconds;
	columns.worldOverSeconds = metrics.onAirWorld.overEither.seconds;
	columns.hasWorldOver = true;
	columns.solidSeconds = metrics.solidOrBlockedSeconds;
	columns.hiddenSeconds = metrics.subjectHiddenSeconds;
	columns.jumps = metrics.onAir.jumps;
	return columns;
}

SuiteRow RunMatch(const std::string &timelinePath, const SuiteOptions &options) {
	auto started = std::chrono::steady_clock::now();
	SuiteRow row;
	std::string name = BaseName(timelinePath);
	row.match = name.substr(0, name.size() - std::string(kTimelineSuffix).size());
	try {
		ReplayOptions replay;
		replay.timelinePath = timelinePath;
		replay.outputPath = options.outputDirectory + "/" + name + ".lab.jsonl";
		replay.props = options.props;
		replay.gameDirectory = options.gameDirectory;
		replay.settings.plannedRigs = options.planned;
		ReplayResult result = RunReplay(replay);
		row.hasPlanCost = result.hasPlanCost;
		row.planCost = result.planCost;

		LogFile output = ReadLogFile(replay.outputPath);
		LogFile timeline = ReadLogFile(timelinePath);
		std::vector<const LogFile *> files = {&output, &timeline};
		row.metrics = ComputeMetrics(MetricsInputOf(files));

		auto rigStarted = std::chrono::steady_clock::now();
		RigMetricsOptions rigOptions;
		rigOptions.limits = options.limits;
		rigOptions.world = &result.map->GetWorld();
		row.rigs = SuiteRigColumnsOf(ComputeRigMetrics(RigMetricsInputOf(output, &timeline), rigOptions));
		row.hasRigs = true;
		row.rigSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - rigStarted).count();

		std::string goldenPath = timelinePath + ".replay.jsonl";
		if (std::filesystem::exists(goldenPath)) {
			LogFile golden = ReadLogFile(goldenPath);
			ShotComparison shots = CompareShots(golden.shots, output.shots, TickIntervalOf(files));
			row.hasGolden = true;
			row.identicalPercent =
			    shots.alignedShots == 0 ? 0.0 : 100.0 * shots.identicalShots / static_cast<double>(shots.alignedShots);
			row.airAgreementPercent = 100.0 * shots.airAgreement;
		}
	} catch (const std::exception &error) {
		// LabError and whatever the library or the standard library throws: an
		// exception leaving a worker thread would end the whole suite.
		row.error = error.what();
	} catch (...) {
		row.error = "unknown error";
	}
	row.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
	return row;
}

// A value with its change against the baseline, as "9.4" or "9.4 (+0.3)".
std::string Cell(double value, const SuiteRow *base, double baseValue, int precision) {
	char text[64];
	if (base == nullptr || std::abs(value - baseValue) < 0.5 * std::pow(10.0, -precision)) {
		std::snprintf(text, sizeof(text), "%.*f", precision, value);
	} else {
		std::snprintf(text, sizeof(text), "%.*f (%+.*f)", precision, value, precision, value - baseValue);
	}
	return text;
}

const SuiteRow *FindRow(const std::vector<SuiteRow> *rows, const std::string &match) {
	if (rows == nullptr) {
		return nullptr;
	}
	for (const SuiteRow &row : *rows) {
		if (row.match == match && row.error.empty()) {
			return &row;
		}
	}
	return nullptr;
}

// The second table: the rigs on air.
std::string FormatRigTable(const std::vector<SuiteRow> &rows, const std::vector<SuiteRow> *baseline,
                           const RigLimits &limits) {
	std::ostringstream out;
	char line[512];
	std::snprintf(line, sizeof(line), "rigs on air (limits %.0f u/s, %.0f deg/s; solid: inside solid or path blocked)\n",
	              limits.speed, limits.turn);
	out << line;
	std::snprintf(line, sizeof(line), "%-34s %-10s %-14s %-14s %-14s %-14s %-14s %-14s %-10s %s\n", "match",
	              "air s", "speed p95", "turn p95", "over limit s", "world over s", "solid s", "hidden s", "jumps",
	              "time");
	out << line;
	double sums[7] = {0, 0, 0, 0, 0, 0, 0};
	int counted = 0, jumps = 0;
	for (const SuiteRow &row : rows) {
		if (!row.error.empty() || !row.hasRigs) {
			continue;
		}
		const SuiteRow *found = FindRow(baseline, row.match);
		const SuiteRow *base = found != nullptr && found->hasRigs ? found : nullptr;
		const SuiteRigColumns &r = row.rigs;
		SuiteRigColumns none;
		const SuiteRigColumns &b = base != nullptr ? base->rigs : none;
		std::string jumpCell = std::to_string(r.jumps);
		if (base != nullptr && r.jumps != b.jumps) {
			jumpCell += " (" + std::string(r.jumps > b.jumps ? "+" : "") + std::to_string(r.jumps - b.jumps) + ")";
		}
		const SuiteRow *worldBase = base != nullptr && b.hasWorldOver ? base : nullptr;
		std::snprintf(line, sizeof(line), "%-34s %-10.1f %-14s %-14s %-14s %-14s %-14s %-14s %-10s %.2fs\n",
		              row.match.c_str(), r.airSeconds, Cell(r.speedP95, base, b.speedP95, 0).c_str(),
		              Cell(r.turnP95, base, b.turnP95, 0).c_str(), Cell(r.overSeconds, base, b.overSeconds, 1).c_str(),
		              Cell(r.worldOverSeconds, worldBase, b.worldOverSeconds, 1).c_str(),
		              Cell(r.solidSeconds, base, b.solidSeconds, 1).c_str(),
		              Cell(r.hiddenSeconds, base, b.hiddenSeconds, 1).c_str(), jumpCell.c_str(), row.rigSeconds);
		out << line;
		const double values[7] = {r.airSeconds,      r.speedP95,    r.turnP95,      r.overSeconds,
		                          r.worldOverSeconds, r.solidSeconds, r.hiddenSeconds};
		for (int index = 0; index < 7; index++) {
			sums[index] += values[index];
		}
		jumps += r.jumps;
		counted++;
	}
	if (counted > 0) {
		std::snprintf(line, sizeof(line), "%-34s %-10.1f %-14.0f %-14.0f %-14.1f %-14.1f %-14.1f %-14.1f %-10s\n",
		              "mean", sums[0] / counted, sums[1] / counted, sums[2] / counted, sums[3] / counted,
		              sums[4] / counted, sums[5] / counted, sums[6] / counted, ("sum " + std::to_string(jumps)).c_str());
		out << line;
	}
	return out.str();
}

// The third table: what the planned rigs' director steps traced.
std::string FormatPlanCostTable(const std::vector<SuiteRow> &rows) {
	std::ostringstream out;
	char line[512];
	int budget = 0;
	for (const SuiteRow &row : rows) {
		budget = row.hasPlanCost ? row.planCost.traceBudget : budget;
	}
	std::snprintf(line, sizeof(line),
	              "planned rigs' traces per director step (budget %d; kept, shortened, deferred, stopped: work the "
	              "budget left out)\n",
	              budget);
	out << line;
	std::snprintf(line, sizeof(line), "%-34s %-10s %-12s %-12s %-12s %-12s %-8s %-10s %-10s %s\n", "match", "steps",
	              "traces", "memo", "max step", "at budget", "kept", "shortened", "deferred", "stopped");
	out << line;
	for (const SuiteRow &row : rows) {
		if (!row.error.empty() || !row.hasPlanCost) {
			continue;
		}
		const PlanCost &cost = row.planCost;
		std::snprintf(line, sizeof(line), "%-34s %-10ld %-12ld %-12ld %-12d %-12ld %-8ld %-10ld %-10ld %ld\n",
		              row.match.c_str(), cost.traces.steps, cost.traces.passedTraces, cost.traces.answeredTraces,
		              cost.traces.maxStepTraces, cost.traces.stepsAtBudget, cost.budget.keptPlans,
		              cost.budget.shortenedPlans, cost.budget.deferredJudgments, cost.stoppedSearches);
		out << line;
	}
	return out.str();
}

double GetNumber(yyjson_val *object, const char *key) {
	yyjson_val *value = yyjson_obj_get(object, key);
	return yyjson_is_num(value) ? yyjson_get_num(value) : 0.0;
}

// A count of a saved row, 0 where a run from before it has none.
int GetCount(yyjson_val *object, const char *key, const std::string &path) {
	yyjson_val *value = yyjson_obj_get(object, key);
	if (value == nullptr) {
		return 0;
	}
	bool isCount = yyjson_is_sint(value) ? yyjson_get_sint(value) >= std::numeric_limits<int>::min() &&
	                                           yyjson_get_sint(value) <= std::numeric_limits<int>::max()
	                                     : yyjson_is_uint(value) &&
	                                           yyjson_get_uint(value) <= uint64_t{std::numeric_limits<int>::max()};
	if (!isCount) {
		throw LabError(path + ": " + key + " is no whole number of the int range");
	}
	return static_cast<int>(yyjson_get_int(value));
}

// A number at a saved run's precision, `decimals` digits after the point.
void AddRounded(yyjson_mut_doc *doc, yyjson_mut_val *object, const char *key, double value, int decimals) {
	double scale = std::pow(10.0, decimals);
	yyjson_mut_obj_add_real(doc, object, key, std::round(value * scale) / scale);
}

// The mean of a column's values at the precision of the other means.
std::string MeanCell(double sum, int count) {
	if (count == 0) {
		return "-";
	}
	char text[32];
	std::snprintf(text, sizeof(text), "%.1f", sum / count);
	return text;
}

}  // namespace

std::string DefaultSuiteDirectory(bool planned) {
	const char *configured = std::getenv("DIRECTOR_SUITE");
	if (configured != nullptr && configured[0] != '\0') {
		return configured;
	}
	return planned ? kGoldenPlannedDirectory : kGoldenDirectory;
}

std::vector<SuiteRow> RunSuite(const SuiteOptions &options) {
	std::vector<std::string> timelines = FindTimelines(options.directory);
	if (timelines.empty()) {
		throw LabError("no *" + std::string(kTimelineSuffix) + " in " + options.directory);
	}
	std::error_code error;
	std::filesystem::create_directories(options.outputDirectory, error);
	if (error) {
		throw LabError("cannot create " + options.outputDirectory + ": " + error.message());
	}

	std::vector<SuiteRow> rows(timelines.size());
	std::atomic<size_t> next{0};
	int jobs = options.jobs > 0 ? options.jobs : static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));
	jobs = std::min<int>(jobs, static_cast<int>(timelines.size()));
	std::vector<std::thread> workers;
	for (int job = 0; job < jobs; job++) {
		workers.emplace_back([&]() {
			for (size_t index = next++; index < timelines.size(); index = next++) {
				rows[index] = RunMatch(timelines[index], options);
			}
		});
	}
	for (std::thread &worker : workers) {
		worker.join();
	}
	return rows;
}

std::string FormatSuite(const std::vector<SuiteRow> &rows, const std::vector<SuiteRow> *baseline,
                        const RigLimits &limits) {
	std::ostringstream out;
	char line[512];
	std::snprintf(line, sizeof(line), "%-34s %-14s %-12s %-12s %-12s %-6s %-6s %-6s %-14s %-14s %-14s %s\n", "match",
	              "cuts/min", "median s", "short %", "dead %", "b&f", "fp run", "jumps", "kills shown %",
	              "same shots %", "same air %", "time");
	out << line;
	double sums[7] = {0, 0, 0, 0, 0, 0, 0};
	int counted = 0, golden = 0;
	for (const SuiteRow &row : rows) {
		if (!row.error.empty()) {
			out << row.match << ": " << row.error << "\n";
			continue;
		}
		const SuiteRow *base = FindRow(baseline, row.match);
		const Metrics &m = row.metrics;
		const Metrics *bm = base != nullptr ? &base->metrics : nullptr;
		std::snprintf(line, sizeof(line), "%-34s %-14s %-12s %-12s %-12s %-6d %-6d %-6d %-14s %-14s %-14s %.2fs\n",
		              row.match.c_str(), Cell(m.cutsPerMinute, base, bm ? bm->cutsPerMinute : 0, 1).c_str(),
		              Cell(m.medianLength, base, bm ? bm->medianLength : 0, 1).c_str(),
		              Cell(m.shortPercent, base, bm ? bm->shortPercent : 0, 1).c_str(),
		              Cell(m.deadPercent, base, bm ? bm->deadPercent : 0, 1).c_str(), m.backAndForth,
		              m.longestFirstPersonRun, m.rigJumps,
		              Cell(m.shownKillsPercent, base, bm ? bm->shownKillsPercent : 0, 1).c_str(),
		              row.hasGolden ? Cell(row.identicalPercent, base, base ? base->identicalPercent : 0, 1).c_str()
		                            : "-",
		              row.hasGolden ? Cell(row.airAgreementPercent, base, base ? base->airAgreementPercent : 0, 1).c_str()
		                            : "-",
		              row.seconds);
		out << line;
		sums[0] += m.cutsPerMinute;
		sums[1] += m.medianLength;
		sums[2] += m.shortPercent;
		sums[3] += m.deadPercent;
		sums[4] += m.shownKillsPercent;
		counted++;
		if (row.hasGolden) {
			sums[5] += row.identicalPercent;
			sums[6] += row.airAgreementPercent;
			golden++;
		}
	}
	if (counted > 0) {
		std::snprintf(line, sizeof(line), "%-34s %-14.1f %-12.1f %-12.1f %-12.1f %-6s %-6s %-6s %-14.1f %-14s %-14s\n",
		              "mean", sums[0] / counted, sums[1] / counted, sums[2] / counted, sums[3] / counted, "", "", "",
		              sums[4] / counted, MeanCell(sums[5], golden).c_str(), MeanCell(sums[6], golden).c_str());
		out << line;
	}
	out << "\n" << FormatRigTable(rows, baseline, limits);
	bool hasPlanCost = std::any_of(rows.begin(), rows.end(), [](const SuiteRow &row) { return row.hasPlanCost; });
	if (hasPlanCost) {
		out << "\n" << FormatPlanCostTable(rows);
	}
	return out.str();
}

std::string SuiteJson(const std::vector<SuiteRow> &rows) {
	JsonDocument document;
	yyjson_mut_doc *doc = document.Get();
	yyjson_mut_val *array = yyjson_mut_arr(doc);
	yyjson_mut_doc_set_root(doc, array);
	for (const SuiteRow &row : rows) {
		const Metrics &m = row.metrics;
		yyjson_mut_val *entry = yyjson_mut_arr_add_obj(doc, array);
		yyjson_mut_obj_add_strncpy(doc, entry, "match", row.match.data(), row.match.size());
		if (row.error.empty()) {
			yyjson_mut_obj_add_null(doc, entry, "error");
		} else {
			yyjson_mut_obj_add_str(doc, entry, "error", "failed");
		}
		AddRounded(doc, entry, "cuts_per_minute", m.cutsPerMinute, 4);
		AddRounded(doc, entry, "median_length", m.medianLength, 4);
		AddRounded(doc, entry, "short_percent", m.shortPercent, 4);
		AddRounded(doc, entry, "dead_percent", m.deadPercent, 4);
		yyjson_mut_obj_add_int(doc, entry, "back_and_forth", m.backAndForth);
		yyjson_mut_obj_add_int(doc, entry, "first_person_run", m.longestFirstPersonRun);
		yyjson_mut_obj_add_int(doc, entry, "rig_jumps", m.rigJumps);
		AddRounded(doc, entry, "kills_shown_percent", m.shownKillsPercent, 4);
		yyjson_mut_obj_add_bool(doc, entry, "has_golden", row.hasGolden);
		AddRounded(doc, entry, "identical_percent", row.identicalPercent, 4);
		AddRounded(doc, entry, "air_agreement_percent", row.airAgreementPercent, 4);
		AddRounded(doc, entry, "rig_air_seconds", row.rigs.airSeconds, 4);
		AddRounded(doc, entry, "rig_speed_p95", row.rigs.speedP95, 4);
		AddRounded(doc, entry, "rig_turn_p95", row.rigs.turnP95, 4);
		AddRounded(doc, entry, "rig_over_seconds", row.rigs.overSeconds, 4);
		AddRounded(doc, entry, "rig_world_over_seconds", row.rigs.worldOverSeconds, 4);
		AddRounded(doc, entry, "rig_solid_seconds", row.rigs.solidSeconds, 4);
		AddRounded(doc, entry, "rig_hidden_seconds", row.rigs.hiddenSeconds, 4);
		yyjson_mut_obj_add_int(doc, entry, "rig_air_jumps", row.rigs.jumps);
		AddRounded(doc, entry, "rig_metric_seconds", row.rigSeconds, 3);
		AddRounded(doc, entry, "seconds", row.seconds, 3);
	}
	return JsonText(doc, true) + "\n";
}

std::vector<SuiteRow> ReadSuiteJson(const std::string &path) {
	std::ifstream file(path);
	if (!file) {
		throw LabError("cannot read " + path);
	}
	std::stringstream text;
	text << file.rdbuf();
	std::string content = text.str();
	std::unique_ptr<yyjson_doc, void (*)(yyjson_doc *)> document(yyjson_read(content.data(), content.size(), 0),
	                                                             yyjson_doc_free);
	if (document == nullptr || !yyjson_is_arr(yyjson_doc_get_root(document.get()))) {
		throw LabError(path + " is no suite result");
	}
	std::vector<SuiteRow> rows;
	size_t index, count;
	yyjson_val *entry;
	yyjson_arr_foreach(yyjson_doc_get_root(document.get()), index, count, entry) {
		SuiteRow row;
		yyjson_val *match = yyjson_obj_get(entry, "match");
		row.match = yyjson_is_str(match) ? std::string(yyjson_get_str(match), yyjson_get_len(match)) : "";
		row.error = yyjson_is_str(yyjson_obj_get(entry, "error")) ? "failed" : "";
		row.metrics.cutsPerMinute = GetNumber(entry, "cuts_per_minute");
		row.metrics.medianLength = GetNumber(entry, "median_length");
		row.metrics.shortPercent = GetNumber(entry, "short_percent");
		row.metrics.deadPercent = GetNumber(entry, "dead_percent");
		row.metrics.backAndForth = GetCount(entry, "back_and_forth", path);
		row.metrics.longestFirstPersonRun = GetCount(entry, "first_person_run", path);
		row.metrics.rigJumps = GetCount(entry, "rig_jumps", path);
		row.metrics.shownKillsPercent = GetNumber(entry, "kills_shown_percent");
		row.hasGolden = yyjson_is_true(yyjson_obj_get(entry, "has_golden"));
		row.identicalPercent = GetNumber(entry, "identical_percent");
		row.airAgreementPercent = GetNumber(entry, "air_agreement_percent");
		row.hasRigs = yyjson_is_num(yyjson_obj_get(entry, "rig_speed_p95"));
		row.rigs.airSeconds = GetNumber(entry, "rig_air_seconds");
		row.rigs.speedP95 = GetNumber(entry, "rig_speed_p95");
		row.rigs.turnP95 = GetNumber(entry, "rig_turn_p95");
		row.rigs.overSeconds = GetNumber(entry, "rig_over_seconds");
		row.rigs.worldOverSeconds = GetNumber(entry, "rig_world_over_seconds");
		row.rigs.hasWorldOver = yyjson_is_num(yyjson_obj_get(entry, "rig_world_over_seconds"));
		row.rigs.solidSeconds = GetNumber(entry, "rig_solid_seconds");
		row.rigs.hiddenSeconds = GetNumber(entry, "rig_hidden_seconds");
		row.rigs.jumps = GetCount(entry, "rig_air_jumps", path);
		row.rigSeconds = GetNumber(entry, "rig_metric_seconds");
		row.seconds = GetNumber(entry, "seconds");
		rows.push_back(row);
	}
	return rows;
}

}  // namespace lab
