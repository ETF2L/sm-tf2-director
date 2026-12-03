// Copyright 2026 ETF2L Contributors, Dave
//
// The suite: every recorded match of a directory replayed through the
// library at once, with the viewer metrics of each cut and, where the plugin's
// replay of the same timeline lies next to it, how close the library comes to
// it. The quick loop for changing the rigs or the policy: change, build, run
// the suite, compare with the last saved run.
#pragma once

#include <string>
#include <vector>

#include "lab/metrics.h"
#include "lab/replay.h"
#include "lab/rig_metrics.h"

namespace lab {

// The main rig metrics of a match, on air (see rig_metrics.h).
struct SuiteRigColumns {
	double airSeconds = 0.0;
	double speedP95 = 0.0;
	double turnP95 = 0.0;
	double overSeconds = 0.0;    // over the speed or the turn limit
	double worldOverSeconds = 0.0;  // the same of the rigs that do not ride with a player
	bool hasWorldOver = false;      // false in a saved run from before that column
	double solidSeconds = 0.0;   // camera inside solid or its path blocked
	double hiddenSeconds = 0.0;  // subject out of view
	int jumps = 0;
};

struct SuiteRow {
	std::string match;  // the timeline's file name without .timeline.jsonl
	std::string error;  // why the match could not be replayed, else empty
	Metrics metrics;
	bool hasGolden = false;
	double identicalPercent = 0.0;  // identical shots of the aligned ones
	double airAgreementPercent = 0.0;
	bool hasRigs = false;  // false in a saved run from before the rig metrics
	SuiteRigColumns rigs;
	double rigSeconds = 0.0;  // computing the rig metrics, traces included
	double seconds = 0.0;
	bool hasPlanCost = false;  // replayed with the planned rigs (not saved)
	PlanCost planCost;
};

struct SuiteOptions {
	std::string directory;   // where the *.timeline.jsonl lie
	std::string outputDirectory;
	int jobs = 0;            // 0: as many as the machine has cores
	bool props = true;
	std::string gameDirectory = DefaultGameDirectory();  // ReplayOptions::gameDirectory
	bool planned = true;  // rig shots on the planned rigs
	RigLimits limits;
};

// The default directory: DIRECTOR_SUITE, else the golden matches of
// etf2l-director, those replayed with the planned rigs or the causal ones
// (golden-planned/ or golden/ in its server/demos/, found from this
// repository's source tree when it was built).
std::string DefaultSuiteDirectory(bool planned);

std::vector<SuiteRow> RunSuite(const SuiteOptions &options);

// The rows as two tables, the cut's metrics and the rigs' on air, with each
// value's change against the baseline's row of the same match where one is
// given; with the planned rigs a third, what their director steps traced.
std::string FormatSuite(const std::vector<SuiteRow> &rows, const std::vector<SuiteRow> *baseline,
                        const RigLimits &limits = {});

std::string SuiteJson(const std::vector<SuiteRow> &rows);
// Reads what SuiteJson wrote; throws LabError.
std::vector<SuiteRow> ReadSuiteJson(const std::string &path);

}  // namespace lab
