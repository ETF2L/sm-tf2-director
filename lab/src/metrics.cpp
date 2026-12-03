// Copyright 2026 ETF2L Contributors, Dave
#include "lab/metrics.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <tuple>

#include "lab/error.h"
#include "lab/printf_format.h"

namespace lab {

namespace {

// The rigs that frame a place: the wide rig and the point rig (MAXPLAYERS + 1).
constexpr int kWideRig = 0;
constexpr int kPointRig = 102;

std::string Printf(const char *format, ...) LAB_PRINTF_FORMAT(1, 2);

std::string Printf(const char *format, ...) {
	va_list arguments;
	va_start(arguments, format);
	va_list copy;
	va_copy(copy, arguments);
	int length = std::vsnprintf(nullptr, 0, format, copy);
	va_end(copy);
	std::string text(static_cast<size_t>(std::max(length, 0)), '\0');
	std::vsnprintf(text.data(), text.size() + 1, format, arguments);
	va_end(arguments);
	return text;
}

// Python's round(value, 1): correctly rounded to one decimal, as printf is.
double RoundToTenth(double value) { return std::strtod(Printf("%.1f", value).c_str(), nullptr); }

// Python's repr of a str that holds no quote or backslash of both kinds.
std::string PythonStringRepr(const std::string &text) {
	bool useDoubleQuotes = text.find('\'') != std::string::npos && text.find('"') == std::string::npos;
	char quote = useDoubleQuotes ? '"' : '\'';
	std::string repr(1, quote);
	for (char character : text) {
		if (character == '\\' || character == quote) {
			repr += '\\';
		}
		repr += character;
	}
	return repr + quote;
}

// alive_at: bisect_right over the client's rows for (tick, True), on the
// rows as they are, as the script's bisect runs. 0 dead, 1 alive, -1 unknown.
int AliveAt(const MetricsInput &input, int client, int tick) {
	auto rows = input.samples.find(client);
	if (rows == input.samples.end() || rows->second.empty()) {
		return -1;
	}
	const std::vector<std::pair<int, bool>> &samples = rows->second;
	size_t low = 0, high = samples.size();
	while (low < high) {
		size_t middle = (low + high) / 2;
		// (tick, True) < (rowTick, alive) only when tick < rowTick: nothing is above True.
		if (tick < samples[middle].first) {
			high = middle;
		} else {
			low = middle + 1;
		}
	}
	return low == 0 ? -1 : (samples[low - 1].second ? 1 : 0);
}

bool IsWorldRig(int rig) { return rig == kWideRig || rig == kPointRig; }

bool DeadRunGreater(const DeadRun &a, const DeadRun &b) {
	return std::tie(a.seconds, a.reason, a.kind, a.target, a.startSecond) >
	       std::tie(b.seconds, b.reason, b.kind, b.target, b.startSecond);
}

}  // namespace

MetricsInput MetricsInputOf(const std::vector<const LogFile *> &files) {
	MetricsInput input;
	input.interval = TickIntervalOf(files);
	for (size_t number = 0; number < files.size(); number++) {
		const LogFile &file = *files[number];
		if (number == 0) {
			input.shots = file.shots;
			for (const RigEntry &rig : file.rigs) {
				input.rigs[rig.rig].push_back(rig);
			}
		}
		for (const SampleEntry &sample : file.samples) {
			input.samples[sample.client].push_back({sample.tick, sample.alive});
		}
		input.facts.insert(input.facts.end(), file.facts.begin(), file.facts.end());
	}
	return input;
}

std::string MissingTimelineWarning(const std::vector<const LogFile *> &files, const std::string &path,
                                   const std::string &remedy) {
	for (const LogFile *file : files) {
		if (!file->samples.empty() || !file->facts.empty()) {
			return "";
		}
	}
	return "warning: " + path +
	       " holds no samples or facts, so the time on dead players reads zero and the kills framed are not "
	       "measured; " +
	       remedy;
}

Metrics ComputeMetrics(const MetricsInput &input) {
	Metrics metrics;
	const double interval = input.interval;
	std::vector<const ShotEntry *> cuts;
	for (const ShotEntry &shot : input.shots) {
		if (!shot.extend) {
			cuts.push_back(&shot);
		}
	}
	metrics.cuts = static_cast<int>(cuts.size());
	if (cuts.empty()) {
		return metrics;
	}
	if (cuts.size() < 2) {
		throw LabError("a single cut has no length to measure");
	}

	std::vector<std::pair<const ShotEntry *, int>> spans;
	for (size_t index = 0; index + 1 < cuts.size(); index++) {
		spans.push_back({cuts[index], cuts[index + 1]->broadcastTick - cuts[index]->broadcastTick});
	}
	std::vector<double> lengths;
	for (const auto &[shot, span] : spans) {
		metrics.totalTicks += span;
		lengths.push_back(span * interval);
	}
	std::sort(lengths.begin(), lengths.end());
	metrics.minutes = metrics.totalTicks * interval / 60.0;

	int deadTicks = 0;
	for (const auto &[shot, span] : spans) {
		if (shot->target && shot->kind != "fixed") {
			int run = 0;
			for (int tick = shot->broadcastTick; tick < shot->broadcastTick + span; tick += 4) {
				run += AliveAt(input, shot->target, tick) == 0 ? 4 : 0;
			}
			deadTicks += run;
			if (run * interval > 1.6) {
				metrics.deadRuns.push_back({RoundToTenth(run * interval), shot->reason, shot->kind, shot->target,
				                            static_cast<long long>(std::nearbyint(shot->broadcastTick * interval)),
				                            shot->broadcastTick});
			}
		}
		if (shot->kind == "rig") {
			auto rows = input.rigs.find(shot->rig);
			if (rows == input.rigs.end()) {
				continue;
			}
			int start = shot->broadcastTick, end = shot->broadcastTick + span;
			for (const RigEntry &row : rows->second) {
				metrics.rigJumps += start < row.tick && row.tick <= end && (row.jumped || !row.usable) ? 1 : 0;
			}
		}
	}
	std::stable_sort(metrics.deadRuns.begin(), metrics.deadRuns.end(), DeadRunGreater);

	for (size_t index = 2; index < cuts.size(); index++) {
		const ShotEntry &first = *cuts[index - 2], &middle = *cuts[index - 1], &last = *cuts[index];
		bool isQuick = (last.broadcastTick - first.broadcastTick) * interval < 10.0;
		bool isPlayerMiddle = middle.kind != "fixed" && !(middle.kind == "rig" && IsWorldRig(middle.rig));
		if (isQuick && isPlayerMiddle && first.target && first.target == last.target &&
		    middle.target != first.target) {
			metrics.backAndForth++;
		}
	}

	int streak = 0;
	for (const ShotEntry *shot : cuts) {
		streak = shot->kind == "first_person" ? streak + 1 : 0;
		metrics.longestFirstPersonRun = std::max(metrics.longestFirstPersonRun, streak);
	}

	std::vector<int> shownEvents;
	for (const ShotEntry &shot : input.shots) {
		if (shot.eventTick) {
			shownEvents.push_back(shot.eventTick);
		}
	}
	std::sort(shownEvents.begin(), shownEvents.end());
	for (const FactEntry &fact : input.facts) {
		if (fact.kind != "kill") {
			continue;
		}
		metrics.kills++;
		metrics.shownKills += std::binary_search(shownEvents.begin(), shownEvents.end(), fact.tick) ? 1 : 0;
	}

	for (const ShotEntry *shot : cuts) {
		std::string name = shot->kind + "/" + shot->reason;
		auto known = std::find_if(metrics.kinds.begin(), metrics.kinds.end(),
		                          [&name](const KindCount &kind) { return kind.name == name; });
		if (known == metrics.kinds.end()) {
			metrics.kinds.push_back({name, 1});
		} else {
			known->count++;
		}
	}
	std::stable_sort(metrics.kinds.begin(), metrics.kinds.end(),
	                 [](const KindCount &a, const KindCount &b) { return a.count > b.count; });

	metrics.cutsPerMinute = metrics.cuts / std::max(metrics.minutes, 0.01);
	metrics.medianLength = lengths[lengths.size() / 2];
	metrics.shortShots = static_cast<int>(std::count_if(lengths.begin(), lengths.end(),
	                                                    [](double length) { return length < 2.0; }));
	metrics.shortPercent = 100.0 * metrics.shortShots / lengths.size();
	metrics.longestLength = lengths.back();
	metrics.deadSeconds = deadTicks * interval;
	metrics.deadPercent = 100.0 * deadTicks / std::max(metrics.totalTicks, 1);
	metrics.shownKillsPercent = metrics.kills ? 100.0 * metrics.shownKills / metrics.kills : 0.0;
	return metrics;
}

std::string FormatMetrics(const Metrics &metrics) {
	if (metrics.cuts == 0) {
		return "no shots\n";
	}
	std::string deadRuns = "[";
	for (size_t index = 0; index < metrics.deadRuns.size() && index < 6; index++) {
		const DeadRun &run = metrics.deadRuns[index];
		deadRuns += Printf("%s(%.1f, %s, %s, %d, %lld)", index ? ", " : "", run.seconds,
		                   PythonStringRepr(run.reason).c_str(), PythonStringRepr(run.kind).c_str(), run.target,
		                   run.startSecond);
	}
	deadRuns += "]";

	std::string text;
	text += Printf("cuts %d over %.1f min = %.1f/min\n", metrics.cuts, metrics.minutes, metrics.cutsPerMinute);
	text += Printf("shot length median %.1fs, under 2s: %d (%.0f%%), longest %.1fs\n", metrics.medianLength,
	               metrics.shortShots, metrics.shortPercent, metrics.longestLength);
	text += Printf("on a dead player: %.1fs (%.1f%%), runs over 1.6s: %zu %s\n", metrics.deadSeconds,
	               metrics.deadPercent, metrics.deadRuns.size(), deadRuns.c_str());
	text += Printf("back and forth within 10s: %d, longest first person run: %d, "
	               "rig shots across a rig jump or lost view: %d\n",
	               metrics.backAndForth, metrics.longestFirstPersonRun, metrics.rigJumps);
	if (metrics.kills) {
		text += Printf("kills framed: %d/%d (%.0f%%)\n", metrics.shownKills, metrics.kills, metrics.shownKillsPercent);
	}
	text += "kinds:";
	for (size_t index = 0; index < metrics.kinds.size(); index++) {
		text += Printf("%s%s %d", index ? ", " : " ", metrics.kinds[index].name.c_str(), metrics.kinds[index].count);
	}
	return text + "\n";
}

yyjson_mut_val *MetricsJson(yyjson_mut_doc *doc, const Metrics &metrics) {
	yyjson_mut_val *object = yyjson_mut_obj(doc);
	yyjson_mut_obj_add_int(doc, object, "cuts", metrics.cuts);
	if (metrics.cuts == 0) {
		return object;
	}
	yyjson_mut_obj_add_int(doc, object, "total_ticks", metrics.totalTicks);
	yyjson_mut_obj_add_real(doc, object, "minutes", metrics.minutes);
	yyjson_mut_obj_add_real(doc, object, "cuts_per_minute", metrics.cutsPerMinute);
	yyjson_mut_obj_add_real(doc, object, "median_length", metrics.medianLength);
	yyjson_mut_obj_add_int(doc, object, "short_shots", metrics.shortShots);
	yyjson_mut_obj_add_real(doc, object, "short_percent", metrics.shortPercent);
	yyjson_mut_obj_add_real(doc, object, "longest_length", metrics.longestLength);
	yyjson_mut_obj_add_real(doc, object, "dead_seconds", metrics.deadSeconds);
	yyjson_mut_obj_add_real(doc, object, "dead_percent", metrics.deadPercent);
	yyjson_mut_val *runs = yyjson_mut_obj_add_arr(doc, object, "dead_runs");
	for (const DeadRun &run : metrics.deadRuns) {
		yyjson_mut_val *entry = yyjson_mut_arr_add_obj(doc, runs);
		yyjson_mut_obj_add_real(doc, entry, "seconds", run.seconds);
		yyjson_mut_obj_add_strcpy(doc, entry, "reason", run.reason.c_str());
		yyjson_mut_obj_add_strcpy(doc, entry, "kind", run.kind.c_str());
		yyjson_mut_obj_add_int(doc, entry, "target", run.target);
		yyjson_mut_obj_add_int(doc, entry, "broadcast_tick", run.broadcastTick);
		yyjson_mut_obj_add_int(doc, entry, "second", run.startSecond);
	}
	yyjson_mut_obj_add_int(doc, object, "back_and_forth", metrics.backAndForth);
	yyjson_mut_obj_add_int(doc, object, "longest_first_person_run", metrics.longestFirstPersonRun);
	yyjson_mut_obj_add_int(doc, object, "rig_jumps", metrics.rigJumps);
	yyjson_mut_obj_add_int(doc, object, "kills", metrics.kills);
	yyjson_mut_obj_add_int(doc, object, "shown_kills", metrics.shownKills);
	yyjson_mut_obj_add_real(doc, object, "shown_kills_percent", metrics.shownKillsPercent);
	yyjson_mut_val *kinds = yyjson_mut_obj_add_obj(doc, object, "kinds");
	for (const KindCount &kind : metrics.kinds) {
		yyjson_mut_obj_add(kinds, yyjson_mut_strcpy(doc, kind.name.c_str()), yyjson_mut_int(doc, kind.count));
	}
	return object;
}

}  // namespace lab
