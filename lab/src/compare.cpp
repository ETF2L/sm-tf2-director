// Copyright 2026 ETF2L Contributors, Dave
#include "lab/compare.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <map>

#include "director/replay.h"
#include "lab/error.h"
#include "lab/printf_format.h"

namespace lab {

namespace {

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

double Percent(int part, int whole) { return whole ? 100.0 * part / whole : 0.0; }

std::vector<ShotEntry> SortedByBroadcastTick(std::vector<ShotEntry> shots) {
	std::stable_sort(shots.begin(), shots.end(),
	                 [](const ShotEntry &a, const ShotEntry &b) { return a.broadcastTick < b.broadcastTick; });
	return shots;
}

// The last shot starting at each broadcast tick.
std::map<int, const ShotEntry *> ShotsByBroadcastTick(const std::vector<ShotEntry> &shots) {
	std::map<int, const ShotEntry *> byTick;
	for (const ShotEntry &shot : shots) {
		byTick[shot.broadcastTick] = &shot;
	}
	return byTick;
}

// Where one shot is on air: [start, end) in broadcast ticks.
struct AirSpan {
	int start = 0;
	int end = 0;
	const ShotEntry *shot = nullptr;
};

std::vector<AirSpan> AirSpansOf(const std::vector<ShotEntry> &sortedShots, double interval) {
	std::vector<AirSpan> spans;
	for (size_t index = 0; index < sortedShots.size(); index++) {
		const ShotEntry &shot = sortedShots[index];
		int end = ClampedTick(shot.broadcastTick + std::round(shot.duration / interval));
		if (index + 1 < sortedShots.size()) {
			end = std::min(end, sortedShots[index + 1].broadcastTick);
		}
		spans.push_back({shot.broadcastTick, std::max(end, shot.broadcastTick), &shot});
	}
	return spans;
}

// The shot on air at every tick from firstTick on, null where none is.
std::vector<const ShotEntry *> OnAirByTick(const std::vector<AirSpan> &spans, int firstTick, int tickCount) {
	std::vector<const ShotEntry *> onAir(static_cast<size_t>(tickCount), nullptr);
	for (const AirSpan &span : spans) {
		for (int tick = span.start; tick < span.end; tick++) {
			onAir[static_cast<size_t>(tick - firstTick)] = span.shot;
		}
	}
	return onAir;
}

bool HaveSameKindAndTarget(const ShotEntry &a, const ShotEntry &b) { return a.kind == b.kind && a.target == b.target; }

double DistanceBetween(const std::array<double, 3> &a, const std::array<double, 3> &b) {
	double x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
	return std::sqrt(x * x + y * y + z * z);
}

Distances DistancesOf(std::vector<double> values) {
	if (values.empty()) {
		return {};
	}
	std::sort(values.begin(), values.end());
	size_t p95 = std::min(values.size() - 1, static_cast<size_t>(0.95 * values.size()));
	return {values[values.size() / 2], values[p95], values.back()};
}

std::string MetricRow(const char *label, const std::string &a, const std::string &b) {
	return Printf("  %-28s %-18s %s\n", label, a.c_str(), b.c_str());
}

// The rows of one side's metrics, "-" for what it does not have.
std::vector<std::string> MetricCells(const Metrics &metrics) {
	if (metrics.cuts == 0) {
		std::vector<std::string> cells(12, "-");
		cells[0] = "0";
		return cells;
	}
	return {
	    Printf("%d", metrics.cuts),
	    Printf("%.1f", metrics.minutes),
	    Printf("%.1f", metrics.cutsPerMinute),
	    Printf("%.1fs", metrics.medianLength),
	    Printf("%d (%.0f%%)", metrics.shortShots, metrics.shortPercent),
	    Printf("%.1fs", metrics.longestLength),
	    Printf("%.1fs (%.1f%%)", metrics.deadSeconds, metrics.deadPercent),
	    Printf("%zu", metrics.deadRuns.size()),
	    Printf("%d", metrics.backAndForth),
	    Printf("%d", metrics.longestFirstPersonRun),
	    Printf("%d", metrics.rigJumps),
	    metrics.kills ? Printf("%d/%d (%.0f%%)", metrics.shownKills, metrics.kills, metrics.shownKillsPercent) : "-",
	};
}

const char *const kMetricLabels[] = {
    "cuts", "minutes", "cuts per minute", "median shot length", "shots under 2s", "longest shot",
    "on a dead player", "dead runs over 1.6s", "back and forth within 10s", "longest first person run",
    "rig shots across a rig jump", "kills framed",
};

std::string RigMetricRowText(const std::string &label, const std::string &a, const std::string &b) {
	return Printf("  %-32s %-40s %s\n", label.c_str(), a.c_str(), b.c_str());
}

std::string DistancesText(const Distances &distances) {
	return Printf("%.1f / %.1f / %.1f", distances.median, distances.p95, distances.max);
}

yyjson_mut_val *ShotJson(yyjson_mut_doc *doc, const std::optional<ShotEntry> &shot) {
	if (!shot) {
		return yyjson_mut_null(doc);
	}
	yyjson_mut_val *object = yyjson_mut_obj(doc);
	yyjson_mut_obj_add_int(doc, object, "broadcast_tick", shot->broadcastTick);
	yyjson_mut_obj_add_strcpy(doc, object, "kind", shot->kind.c_str());
	yyjson_mut_obj_add_int(doc, object, "target", shot->target);
	yyjson_mut_obj_add_int(doc, object, "target2", shot->target2);
	yyjson_mut_obj_add_int(doc, object, "rig", shot->rig);
	yyjson_mut_obj_add_int(doc, object, "camera", shot->camera);
	yyjson_mut_obj_add_strcpy(doc, object, "reason", shot->reason.c_str());
	yyjson_mut_obj_add_real(doc, object, "duration", shot->duration);
	yyjson_mut_obj_add_real(doc, object, "score", shot->score);
	yyjson_mut_obj_add_int(doc, object, "event_tick", shot->eventTick);
	yyjson_mut_obj_add_bool(doc, object, "extend", shot->extend);
	return object;
}

yyjson_mut_val *DistancesJson(yyjson_mut_doc *doc, const Distances &distances) {
	yyjson_mut_val *object = yyjson_mut_obj(doc);
	yyjson_mut_obj_add_real(doc, object, "median", distances.median);
	yyjson_mut_obj_add_real(doc, object, "p95", distances.p95);
	yyjson_mut_obj_add_real(doc, object, "max", distances.max);
	return object;
}

}  // namespace

bool AreIdenticalShots(const ShotEntry &a, const ShotEntry &b) {
	return a.kind == b.kind && a.target == b.target && a.target2 == b.target2 && a.rig == b.rig &&
	       a.camera == b.camera && a.reason == b.reason && std::fabs(a.duration - b.duration) <= 0.01 + 1e-9 &&
	       std::fabs(a.score - b.score) <= 0.5;
}

ShotComparison CompareShots(const std::vector<ShotEntry> &a, const std::vector<ShotEntry> &b, double interval) {
	if (!IsLogTickInterval(interval)) {
		throw LabError("shots are compared at a log's tick interval, not " + std::to_string(interval));
	}
	ShotComparison comparison;
	comparison.shotsA = static_cast<int>(a.size());
	comparison.shotsB = static_cast<int>(b.size());
	std::vector<ShotEntry> sortedA = SortedByBroadcastTick(a), sortedB = SortedByBroadcastTick(b);
	std::map<int, const ShotEntry *> byTickA = ShotsByBroadcastTick(sortedA), byTickB = ShotsByBroadcastTick(sortedB);

	std::map<int, std::pair<const ShotEntry *, const ShotEntry *>> byTick;
	for (const auto &[tick, shot] : byTickA) {
		byTick[tick].first = shot;
	}
	for (const auto &[tick, shot] : byTickB) {
		byTick[tick].second = shot;
	}
	for (const auto &[tick, pair] : byTick) {
		const auto &[shotA, shotB] = pair;
		bool isAligned = shotA && shotB;
		bool isIdentical = isAligned && AreIdenticalShots(*shotA, *shotB);
		comparison.alignedShots += isAligned ? 1 : 0;
		comparison.identicalShots += isIdentical ? 1 : 0;
		comparison.sameKindAndTarget += isAligned && HaveSameKindAndTarget(*shotA, *shotB) ? 1 : 0;
		if (isIdentical) {
			continue;
		}
		comparison.divergences++;
		if (comparison.firstDivergences.size() < kFirstDivergences) {
			ShotDivergence divergence;
			divergence.broadcastTick = tick;
			if (shotA) {
				divergence.a = *shotA;
			}
			if (shotB) {
				divergence.b = *shotB;
			}
			comparison.firstDivergences.push_back(std::move(divergence));
		}
	}

	std::vector<AirSpan> spansA = AirSpansOf(sortedA, interval), spansB = AirSpansOf(sortedB, interval);
	if (spansA.empty() && spansB.empty()) {
		return comparison;
	}
	int firstTick = std::min(spansA.empty() ? spansB.front().start : spansA.front().start,
	                         spansB.empty() ? spansA.front().start : spansB.front().start);
	int lastTick = firstTick;
	for (const std::vector<AirSpan> *spans : {&spansA, &spansB}) {
		for (const AirSpan &span : *spans) {
			lastTick = std::max(lastTick, span.end);
		}
	}
	// One entry per tick of the span below: refused past what a replay steps
	// through, as a corrupt file's shots could span 2^31 ticks.
	int64_t spanTicks = int64_t{lastTick} - firstTick;
	if (static_cast<double>(spanTicks) * interval > director::kMaxReplaySeconds) {
		throw LabError("the shots span ticks " + std::to_string(firstTick) + " to " + std::to_string(lastTick) +
		               ", more than a replay steps through (" +
		               std::to_string(static_cast<int>(director::kMaxReplaySeconds)) + " seconds)");
	}
	int tickCount = static_cast<int>(spanTicks);
	std::vector<const ShotEntry *> onAirA = OnAirByTick(spansA, firstTick, tickCount);
	std::vector<const ShotEntry *> onAirB = OnAirByTick(spansB, firstTick, tickCount);
	for (int index = 0; index < tickCount; index++) {
		const ShotEntry *shotA = onAirA[static_cast<size_t>(index)], *shotB = onAirB[static_cast<size_t>(index)];
		comparison.airTicksA += shotA ? 1 : 0;
		comparison.airTicksB += shotB ? 1 : 0;
		comparison.airTicksEither += shotA || shotB ? 1 : 0;
		comparison.airTicksAgreeing += shotA && shotB && HaveSameKindAndTarget(*shotA, *shotB) ? 1 : 0;
	}
	comparison.airAgreement =
	    comparison.airTicksEither ? static_cast<double>(comparison.airTicksAgreeing) / comparison.airTicksEither : 0.0;
	return comparison;
}

std::vector<RigComparison> CompareRigs(const std::vector<RigEntry> &a, const std::vector<RigEntry> &b) {
	std::map<int, std::map<int, const RigEntry *>> byRigA, byRigB;
	for (const RigEntry &rig : a) {
		byRigA[rig.rig][rig.tick] = &rig;
	}
	for (const RigEntry &rig : b) {
		byRigB[rig.rig][rig.tick] = &rig;
	}
	std::vector<RigComparison> comparisons;
	for (const auto &[rig, ticksA] : byRigA) {
		auto ticksB = byRigB.find(rig);
		if (ticksB == byRigB.end()) {
			continue;
		}
		RigComparison comparison;
		comparison.rig = rig;
		std::vector<double> originDistances, lookDistances;
		int usableAgreeing = 0, jumpedAgreeing = 0;
		for (const auto &[tick, rowA] : ticksA) {
			auto rowB = ticksB->second.find(tick);
			if (rowB == ticksB->second.end()) {
				continue;
			}
			double originDistance = DistanceBetween(rowA->origin, rowB->second->origin);
			originDistances.push_back(originDistance);
			lookDistances.push_back(DistanceBetween(rowA->look, rowB->second->look));
			usableAgreeing += rowA->usable == rowB->second->usable ? 1 : 0;
			jumpedAgreeing += rowA->jumped == rowB->second->jumped ? 1 : 0;
			if (originDistance <= kOriginDivergence) {
				continue;
			}
			comparison.originDivergences++;
			if (comparison.firstOriginDivergences.size() < kFirstDivergences) {
				comparison.firstOriginDivergences.push_back({tick, originDistance});
			}
		}
		comparison.samples = static_cast<int>(originDistances.size());
		if (comparison.samples == 0) {
			continue;
		}
		comparison.origin = DistancesOf(originDistances);
		comparison.look = DistancesOf(lookDistances);
		comparison.usableAgreement = Percent(usableAgreeing, comparison.samples);
		comparison.jumpedAgreement = Percent(jumpedAgreeing, comparison.samples);
		comparisons.push_back(std::move(comparison));
	}
	return comparisons;
}

Comparison CompareReplays(const LogFile &a, const LogFile &b, const LogFile *timeline,
                          const RigMetricsOptions &rigOptions) {
	Comparison comparison;
	comparison.pathA = a.path;
	comparison.pathB = b.path;
	std::vector<const LogFile *> filesA = {&a}, filesB = {&b};
	if (timeline) {
		comparison.timelinePath = timeline->path;
		filesA.push_back(timeline);
		filesB.push_back(timeline);
	}
	comparison.interval = TickIntervalOf(filesA);
	comparison.shots = CompareShots(a.shots, b.shots, comparison.interval);
	comparison.rigs = CompareRigs(a.rigs, b.rigs);
	comparison.metricsA = ComputeMetrics(MetricsInputOf(filesA));
	comparison.metricsB = ComputeMetrics(MetricsInputOf(filesB));
	comparison.rigMetricsA = ComputeRigMetrics(RigMetricsInputOf(a, timeline), rigOptions);
	comparison.rigMetricsB = ComputeRigMetrics(RigMetricsInputOf(b, timeline), rigOptions);
	return comparison;
}

std::string DescribeShot(const ShotEntry &shot) {
	std::string where = shot.kind == "rig"     ? Printf(" rig %d", shot.rig)
	                    : shot.kind == "fixed" ? Printf(" camera %d", shot.camera)
	                                           : std::string();
	return Printf("%s/%s target %d target2 %d%s %.2fs score %.1f%s", shot.kind.c_str(), shot.reason.c_str(),
	              shot.target, shot.target2, where.c_str(), shot.duration, shot.score, shot.extend ? " extend" : "");
}

std::string FormatComparison(const Comparison &comparison) {
	const ShotComparison &shots = comparison.shots;
	const double interval = comparison.interval;
	std::string text;
	text += "A: " + comparison.pathA + "\n";
	text += "B: " + comparison.pathB + "\n";
	text += comparison.timelinePath.empty() ? Printf("timeline: none (tick interval %g)\n", interval)
	                                        : "timeline: " + comparison.timelinePath + "\n";

	text += "\nshots\n";
	text += Printf("  A %d, B %d, at the same broadcast tick %d\n", shots.shotsA, shots.shotsB, shots.alignedShots);
	text += Printf("  identical %d (%.1f%%), same kind and target %d (%.1f%%) of those at the same tick\n",
	               shots.identicalShots, Percent(shots.identicalShots, shots.alignedShots), shots.sameKindAndTarget,
	               Percent(shots.sameKindAndTarget, shots.alignedShots));
	text += Printf("  broadcast ticks without the same shot in both: %d\n", shots.divergences);
	text += Printf("  air time A %.1fs, B %.1fs, either %.1fs; same kind and target on %.1f%%\n",
	               shots.airTicksA * interval, shots.airTicksB * interval, shots.airTicksEither * interval,
	               100.0 * shots.airAgreement);
	if (!shots.firstDivergences.empty()) {
		text += "  first divergences:\n";
	}
	for (const ShotDivergence &divergence : shots.firstDivergences) {
		text += Printf("    %d (%.1fs)\n", divergence.broadcastTick, divergence.broadcastTick * interval);
		text += "      A: " + (divergence.a ? DescribeShot(*divergence.a) : std::string("none")) + "\n";
		text += "      B: " + (divergence.b ? DescribeShot(*divergence.b) : std::string("none")) + "\n";
	}

	text += "\nrigs (distances in units: median / p95 / max)\n";
	if (comparison.rigs.empty()) {
		text += "  none sampled by both\n";
	} else {
		text += Printf("  %5s %8s  %-24s %-24s %8s %8s %8s\n", "rig", "samples", "origin", "look", "usable", "jumped",
		               "over 32");
	}
	for (const RigComparison &rig : comparison.rigs) {
		text += Printf("  %5d %8d  %-24s %-24s %7.1f%% %7.1f%% %8d\n", rig.rig, rig.samples,
		               DistancesText(rig.origin).c_str(), DistancesText(rig.look).c_str(), rig.usableAgreement,
		               rig.jumpedAgreement, rig.originDivergences);
	}
	for (const RigComparison &rig : comparison.rigs) {
		if (rig.firstOriginDivergences.empty()) {
			continue;
		}
		text += Printf("  rig %d origin over 32 units at", rig.rig);
		for (const RigDivergence &divergence : rig.firstOriginDivergences) {
			text += Printf(" %d (%.0f)", divergence.tick, divergence.distance);
		}
		text += "\n";
	}

	text += "\nmetrics\n";
	text += MetricRow("", "A", "B");
	std::vector<std::string> cellsA = MetricCells(comparison.metricsA), cellsB = MetricCells(comparison.metricsB);
	for (size_t index = 0; index < cellsA.size(); index++) {
		text += MetricRow(kMetricLabels[index], cellsA[index], cellsB[index]);
	}

	std::vector<RigMetricRow> rigRowsA = RigMetricRows(comparison.rigMetricsA);
	std::vector<RigMetricRow> rigRowsB = RigMetricRows(comparison.rigMetricsB);
	text += "\nrig metrics on air\n";
	text += RigMetricRowText("", "A", "B");
	for (size_t index = 0; index < rigRowsA.size(); index++) {
		text += RigMetricRowText(rigRowsA[index].label, rigRowsA[index].onAir, rigRowsB[index].onAir);
	}
	text += "\nrig metrics of all rigs\n";
	text += RigMetricRowText("", "A", "B");
	for (size_t index = 0; index < rigRowsA.size(); index++) {
		if (rigRowsA[index].all != "-" || rigRowsB[index].all != "-") {
			text += RigMetricRowText(rigRowsA[index].label, rigRowsA[index].all, rigRowsB[index].all);
		}
	}
	return text;
}

yyjson_mut_val *ComparisonJson(yyjson_mut_doc *doc, const Comparison &comparison) {
	const ShotComparison &shots = comparison.shots;
	yyjson_mut_val *root = yyjson_mut_obj(doc);
	yyjson_mut_obj_add_strcpy(doc, root, "a", comparison.pathA.c_str());
	yyjson_mut_obj_add_strcpy(doc, root, "b", comparison.pathB.c_str());
	if (comparison.timelinePath.empty()) {
		yyjson_mut_obj_add_null(doc, root, "timeline");
	} else {
		yyjson_mut_obj_add_strcpy(doc, root, "timeline", comparison.timelinePath.c_str());
	}
	yyjson_mut_obj_add_real(doc, root, "tick_interval", comparison.interval);

	yyjson_mut_val *shotsJson = yyjson_mut_obj_add_obj(doc, root, "shots");
	yyjson_mut_obj_add_int(doc, shotsJson, "a", shots.shotsA);
	yyjson_mut_obj_add_int(doc, shotsJson, "b", shots.shotsB);
	yyjson_mut_obj_add_int(doc, shotsJson, "aligned", shots.alignedShots);
	yyjson_mut_obj_add_int(doc, shotsJson, "identical", shots.identicalShots);
	yyjson_mut_obj_add_int(doc, shotsJson, "same_kind_and_target", shots.sameKindAndTarget);
	yyjson_mut_obj_add_int(doc, shotsJson, "divergences", shots.divergences);
	yyjson_mut_val *divergences = yyjson_mut_obj_add_arr(doc, shotsJson, "first_divergences");
	for (const ShotDivergence &divergence : shots.firstDivergences) {
		yyjson_mut_val *entry = yyjson_mut_arr_add_obj(doc, divergences);
		yyjson_mut_obj_add_int(doc, entry, "broadcast_tick", divergence.broadcastTick);
		yyjson_mut_obj_add_val(doc, entry, "a", ShotJson(doc, divergence.a));
		yyjson_mut_obj_add_val(doc, entry, "b", ShotJson(doc, divergence.b));
	}
	yyjson_mut_val *air = yyjson_mut_obj_add_obj(doc, shotsJson, "air_ticks");
	yyjson_mut_obj_add_int(doc, air, "a", shots.airTicksA);
	yyjson_mut_obj_add_int(doc, air, "b", shots.airTicksB);
	yyjson_mut_obj_add_int(doc, air, "either", shots.airTicksEither);
	yyjson_mut_obj_add_int(doc, air, "agreeing", shots.airTicksAgreeing);
	yyjson_mut_obj_add_real(doc, shotsJson, "air_agreement", shots.airAgreement);

	yyjson_mut_val *rigs = yyjson_mut_obj_add_arr(doc, root, "rigs");
	for (const RigComparison &rig : comparison.rigs) {
		yyjson_mut_val *entry = yyjson_mut_arr_add_obj(doc, rigs);
		yyjson_mut_obj_add_int(doc, entry, "rig", rig.rig);
		yyjson_mut_obj_add_int(doc, entry, "samples", rig.samples);
		yyjson_mut_obj_add_val(doc, entry, "origin", DistancesJson(doc, rig.origin));
		yyjson_mut_obj_add_val(doc, entry, "look", DistancesJson(doc, rig.look));
		yyjson_mut_obj_add_real(doc, entry, "usable_agreement", rig.usableAgreement);
		yyjson_mut_obj_add_real(doc, entry, "jumped_agreement", rig.jumpedAgreement);
		yyjson_mut_obj_add_int(doc, entry, "origin_divergences", rig.originDivergences);
		yyjson_mut_val *first = yyjson_mut_obj_add_arr(doc, entry, "first_origin_divergences");
		for (const RigDivergence &divergence : rig.firstOriginDivergences) {
			yyjson_mut_val *item = yyjson_mut_arr_add_obj(doc, first);
			yyjson_mut_obj_add_int(doc, item, "tick", divergence.tick);
			yyjson_mut_obj_add_real(doc, item, "distance", divergence.distance);
		}
	}

	yyjson_mut_val *metrics = yyjson_mut_obj_add_obj(doc, root, "metrics");
	yyjson_mut_obj_add_val(doc, metrics, "a", MetricsJson(doc, comparison.metricsA));
	yyjson_mut_obj_add_val(doc, metrics, "b", MetricsJson(doc, comparison.metricsB));

	yyjson_mut_val *rigMetrics = yyjson_mut_obj_add_obj(doc, root, "rig_metrics");
	yyjson_mut_obj_add_val(doc, rigMetrics, "a", RigMetricsJson(doc, comparison.rigMetricsA));
	yyjson_mut_obj_add_val(doc, rigMetrics, "b", RigMetricsJson(doc, comparison.rigMetricsB));
	return root;
}

}  // namespace lab
