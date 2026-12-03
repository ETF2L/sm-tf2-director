// Copyright 2026 ETF2L Contributors, Dave
//
// How the camera rigs move, from a replay output's rig and shot lines: speed
// of the camera and of its look point, acceleration, the view's turn rate,
// jumps and time over the speed and turn limits, for the rig on air (each
// rig shot's rig over the shot's air time) and for all rigs. With a world,
// the on-air samples are also traced: the camera inside solid, its path from
// the previous sample blocked, and the shot's subject out of view.
//
// Every number is weighted by time, so it does not depend on how often the
// rigs were sampled: a segment between two samples counts for the part of its
// time that lies on air, a sample's state holds until the next sample.
#pragma once

#include <array>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "director/world.h"
#include "lab/log_file.h"
#include "yyjson.h"

namespace lab {

// A player's position from the timeline, for the subject's eyes.
struct SubjectSample {
	int tick = 0;
	std::array<double, 3> origin{};
	bool alive = false;
};

struct RigMetricsInput {
	double interval = 0.015;
	std::vector<ShotEntry> shots;
	std::map<int, std::vector<RigEntry>> rigs;               // by rig index, sorted by tick
	std::map<int, std::vector<SubjectSample>> subjects;      // by client, sorted by tick
};

// The replay output's shots and rigs and the timeline's samples (optional:
// without it, no subject is known).
RigMetricsInput RigMetricsInputOf(const LogFile &replay, const LogFile *timeline);

// The plan's start values for the planned rigs.
struct RigLimits {
	double speed = 600.0;  // units per second
	double turn = 120.0;   // degrees per second
};

struct RigMetricsOptions {
	RigLimits limits;
	const director::World *world = nullptr;  // null: no traces
};

// A time weighted distribution: half the time is at or below the median.
struct Spread {
	double median = 0.0;
	double p95 = 0.0;
	double max = 0.0;
};

struct Violations {
	int count = 0;  // stretches of consecutive segments over the limit
	double seconds = 0.0;
};

// The motion of the rigs in one scope (on air, or all rigs).
struct RigMotion {
	double seconds = 0.0;  // time covered by measured segments
	Spread speed;          // camera, units per second
	Spread lookSpeed;      // look point, units per second
	Spread acceleration;   // camera, units per second squared
	Spread turnRate;       // view direction (camera to look), degrees per second
	int jumps = 0;
	std::map<int, int> jumpsByCause;  // RigEntry::cause -> count
	Violations overSpeed;
	Violations overTurn;
	Violations overEither;
};

// What one rig line shows, for drawing: the segment from the previous
// sample of the same rig to this one, and the traces at this sample.
struct RigSampleDetail {
	double speed = NAN;     // none for the first sample, after a gap or a jump
	double turnRate = NAN;
	bool onAir = false;     // the sample's tick is on air on this rig
	bool traced = false;    // on air with a world
	bool inSolid = false;
	bool pathBlocked = false;
	bool subjectChecked = false;  // the subject was alive and sampled
	bool subjectHidden = false;
};

struct RigMetrics {
	RigLimits limits;
	bool traced = false;         // a world was given
	bool hasSubjects = false;    // a timeline was given
	double airSeconds = 0.0;     // rig shots on air
	RigMotion onAir;
	RigMotion all;
	// On air, the rigs that do not ride with a player (every rig but the
	// causal follow rigs 1 to 101 and the planned follow rig 103): their
	// speed is the camera's own, which the limits are about.
	RigMotion onAirWorld;
	double inSolidSeconds = 0.0;
	double pathBlockedSeconds = 0.0;
	double solidOrBlockedSeconds = 0.0;
	double subjectCheckedSeconds = 0.0;
	double subjectHiddenSeconds = 0.0;
	int traces = 0;
	double traceSeconds = 0.0;  // wall time spent tracing
	// By rig index, one per line of RigMetricsInput::rigs, in its order.
	std::map<int, std::vector<RigSampleDetail>> details;
};

// True for the rigs that ride with the player they follow.
bool IsRidingRig(int rig);

RigMetrics ComputeRigMetrics(const RigMetricsInput &input, const RigMetricsOptions &options);

// One row of the text: a label and its value on air and for all rigs ("-"
// where the scope has none).
struct RigMetricRow {
	std::string label;
	std::string onAir;
	std::string all;
};

std::vector<RigMetricRow> RigMetricRows(const RigMetrics &metrics);

std::string FormatRigMetrics(const RigMetrics &metrics);
yyjson_mut_val *RigMetricsJson(yyjson_mut_doc *doc, const RigMetrics &metrics);

}  // namespace lab
