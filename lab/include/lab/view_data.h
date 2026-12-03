// Copyright 2026 ETF2L Contributors, Dave
//
// What the view page shows, as the JSON embedded in it: the timeline's
// players and facts, one track per replay output (its shots, rigs and
// metrics) and the optional backdrop of the map.
#pragma once

#include <optional>
#include <string>

#include "director/world.h"
#include "lab/log_file.h"
#include "lab/rig_metrics.h"

namespace lab {

// Where the timeline's players were sampled.
struct SampleBounds {
	double minX = 0.0;
	double minY = 0.0;
	double maxX = 0.0;
	double maxY = 0.0;
	double minZ = 0.0;
	double maxZ = 0.0;
};

// Throws LabError for a timeline without samples.
SampleBounds SampleBoundsOf(const LogFile &timeline);

// A PNG laid under the map, its top left corner at (minX, maxY).
struct Backdrop {
	std::string pngDataUrl;
	double minX = 0.0;
	double maxY = 0.0;
	double cell = 16.0;  // world units per pixel
	int width = 0;
	int height = 0;
};

struct ViewInput {
	const LogFile *timeline = nullptr;
	const LogFile *replay = nullptr;
	const LogFile *compare = nullptr;  // optional second replay output
	std::optional<Backdrop> backdrop;
	const director::World *world = nullptr;  // traces of the rig metrics; null: none
	RigLimits limits;
};

// ASCII JSON text with every '<' written as the escape \u003c, the same
// JSON: inside a script element no "</script" can end it and no "<!--"
// can put the HTML parser into its escaped states.
std::string EscapedForScript(const std::string &json);

// Compact ASCII JSON (EscapedForScript), safe inside a script element.
std::string ViewDataJson(const ViewInput &input);

// The self-contained HTML page around the data.
std::string ViewPage(const std::string &title, const std::string &dataJson);

}  // namespace lab
