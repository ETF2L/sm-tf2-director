// Copyright 2026 ETF2L Contributors, Dave
//
// The comparison of two replay outputs of the same timeline, such as the
// plugin's and the library's: their shots aligned by broadcast tick, the air
// time on which both show the same, and their rigs at the ticks both sampled.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "lab/log_file.h"
#include "lab/metrics.h"
#include "lab/rig_metrics.h"
#include "yyjson.h"

namespace lab {

// A broadcast tick where the outputs do not have the same shot.
struct ShotDivergence {
	int broadcastTick = 0;
	std::optional<ShotEntry> a;  // none: no shot starts there
	std::optional<ShotEntry> b;
};

struct ShotComparison {
	int shotsA = 0;
	int shotsB = 0;
	int alignedShots = 0;  // broadcast ticks with a shot in both
	int identicalShots = 0;
	int sameKindAndTarget = 0;
	int divergences = 0;  // broadcast ticks of either without the same shot in both
	std::vector<ShotDivergence> firstDivergences;  // the first 10
	int airTicksA = 0;
	int airTicksB = 0;
	int airTicksEither = 0;
	int airTicksAgreeing = 0;  // both on air with the same kind and target
	double airAgreement = 0.0;  // airTicksAgreeing / airTicksEither, 0 to 1
};

// A distance between both sides beyond kOriginDivergence units.
struct RigDivergence {
	int tick = 0;
	double distance = 0.0;
};

struct Distances {
	double median = 0.0;
	double p95 = 0.0;
	double max = 0.0;
};

struct RigComparison {
	int rig = 0;
	int samples = 0;  // ticks both sampled
	Distances origin;
	Distances look;
	double usableAgreement = 0.0;  // percent
	double jumpedAgreement = 0.0;  // percent
	int originDivergences = 0;
	std::vector<RigDivergence> firstOriginDivergences;  // the first 10
};

constexpr double kOriginDivergence = 32.0;
constexpr size_t kFirstDivergences = 10;

// Shots are identical with the same kind, target, target2, rig, camera and
// reason, durations within 0.01 seconds and scores within 0.5.
bool AreIdenticalShots(const ShotEntry &a, const ShotEntry &b);

// The shots' air time: each shot is on air from its broadcast tick for its
// duration, until the next shot starts. Throws LabError for a tick interval
// a log may not have (IsLogTickInterval) and for shots whose air spans more
// than director::kMaxReplaySeconds.
ShotComparison CompareShots(const std::vector<ShotEntry> &a, const std::vector<ShotEntry> &b, double interval);

// Every rig index both sampled, in index order.
std::vector<RigComparison> CompareRigs(const std::vector<RigEntry> &a, const std::vector<RigEntry> &b);

struct Comparison {
	std::string pathA;
	std::string pathB;
	std::string timelinePath;  // empty without one
	double interval = 0.015;
	ShotComparison shots;
	std::vector<RigComparison> rigs;
	Metrics metricsA;
	Metrics metricsB;
	RigMetrics rigMetricsA;
	RigMetrics rigMetricsB;
};

// The timeline gives the tick interval, the metrics' samples and facts and
// the rig metrics' subjects; the rig options' world their traces.
Comparison CompareReplays(const LogFile &a, const LogFile &b, const LogFile *timeline,
                          const RigMetricsOptions &rigOptions = {});

std::string FormatComparison(const Comparison &comparison);
yyjson_mut_val *ComparisonJson(yyjson_mut_doc *doc, const Comparison &comparison);

// One line about a shot: kind/reason, target, rig or camera, duration, score.
std::string DescribeShot(const ShotEntry &shot);

}  // namespace lab
