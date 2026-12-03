// Copyright 2026 ETF2L Contributors, Dave
//
// tf2-director view: one self-contained HTML page for looking at a cut.
#include <chrono>
#include <cstdio>
#include <fstream>
#include <memory>
#include <optional>

#include "director/bsp/map.h"
#include "lab/args.h"
#include "lab/commands.h"
#include "lab/error.h"
#include "lab/height_map.h"
#include "lab/log_file.h"
#include "lab/png.h"
#include "lab/replay.h"
#include "lab/view_data.h"

namespace lab {

namespace {

constexpr double kBackdropMargin = 384.0;
constexpr double kAboveHighestSample = 128.0;
constexpr double kBelowLowestSample = 1024.0;
constexpr double kFineCell = 16.0;
constexpr double kCoarseCell = 32.0;
constexpr double kMaxFineCells = 400000.0;

// The height map of the BSP world under where the players were sampled.
Backdrop BackdropOf(const director::World &world, const SampleBounds &bounds) {
	HeightMapArea area;
	area.minX = bounds.minX - kBackdropMargin;
	area.maxX = bounds.maxX + kBackdropMargin;
	area.minY = bounds.minY - kBackdropMargin;
	area.maxY = bounds.maxY + kBackdropMargin;
	area.topZ = bounds.maxZ + kAboveHighestSample;
	area.bottomZ = bounds.minZ - kBelowLowestSample;
	double fineCells = (area.maxX - area.minX) / kFineCell * ((area.maxY - area.minY) / kFineCell);
	area.cell = fineCells <= kMaxFineCells ? kFineCell : kCoarseCell;

	HeightMap heights = TraceHeightMap(world, area);
	Backdrop backdrop;
	backdrop.pngDataUrl =
	    "data:image/png;base64," + Base64(EncodeGrayAlphaPng(heights.width, heights.height, ShadeHeightMap(heights)));
	backdrop.minX = heights.minX;
	backdrop.maxY = heights.maxY;
	backdrop.cell = heights.cell;
	backdrop.width = heights.width;
	backdrop.height = heights.height;
	return backdrop;
}

void WriteFile(const std::string &path, const std::string &content) {
	std::ofstream output(path, std::ios::binary | std::ios::trunc);
	output << content;
	output.close();
	if (!output) {
		throw LabError(path + ": cannot be written");
	}
}

int RunView(const std::vector<std::string> &words) {
	Args args =
	    Args::Parse(words, {{"no-props"}, {"compare", "map", "game", "output", "speed", "turn"}, {{"o", "output"}}});
	if (args.Positional().size() != 2) {
		throw LabError("view takes TIMELINE REPLAY (see tf2-director view --help)");
	}
	auto started = std::chrono::steady_clock::now();
	LogFile timeline = ReadLogFile(args.Positional()[0]);
	LogFile replay = ReadLogFile(args.Positional()[1]);
	std::optional<LogFile> compare;
	if (std::optional<std::string> path = args.Value("compare")) {
		compare = ReadLogFile(*path);
	}
	ViewInput input;
	input.timeline = &timeline;
	input.replay = &replay;
	input.compare = compare ? &*compare : nullptr;
	input.limits.speed = args.Number("speed", input.limits.speed);
	input.limits.turn = args.Number("turn", input.limits.turn);
	std::shared_ptr<const director::bsp::Map> map;
	if (std::optional<std::string> bspPath = args.Value("map")) {
		map = LoadMap(*bspPath, !args.Has("no-props"), args.Value("game").value_or(DefaultGameDirectory()));
		input.world = &map->GetWorld();
		input.backdrop = BackdropOf(*input.world, SampleBoundsOf(timeline));
	}
	std::string title = (timeline.recordings.empty() ? BaseName(timeline.path) : timeline.recordings.back().map) +
	                    " - tf2-director view";
	std::string page = ViewPage(title, ViewDataJson(input));
	std::string outputPath = args.Value("output").value_or(BaseName(replay.path) + ".html");
	WriteFile(outputPath, page);
	double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
	std::fprintf(stderr, "wrote %s (%zu bytes) in %.1fs\n", outputPath.c_str(), page.size(), seconds);
	return 0;
}

}  // namespace

extern const Command kViewCommand = {
    "view",
    "writes one HTML page for looking at a cut",
    "usage: tf2-director view TIMELINE REPLAY [--compare REPLAY2] [--map PATH.bsp] [--speed 600] [--turn 120]\n"
    "                         [--game DIR] [--no-props] [-o OUT.html]\n"
    "\n"
    "Writes one self-contained HTML file (no network) that shows a cut on a\n"
    "top-down map: the players of TIMELINE as dots in team colors, the shot of\n"
    "REPLAY on air at the slider's broadcast tick with its target highlighted,\n"
    "rig cameras with their look point and path, fixed cameras with their view,\n"
    "facts on the timeline and briefly on the map, a shot list that seeks on a\n"
    "click, and the metrics of tf2-director metrics and rigs. The on-air rig's\n"
    "path is drawn with every sample of the 5 seconds around the slider, red where\n"
    "a segment is over the speed limit, orange over the turn limit, with marks at\n"
    "samples inside solid or behind a blocked path (squares) and with the subject\n"
    "hidden (rings); the side panel shows the current segment's speed and turn\n"
    "rate. Drag to pan, wheel to zoom, double click to fit, space plays, arrows\n"
    "seek 5 s (with shift 30 s).\n"
    "\n"
    "  --compare REPLAY2   a second replay output of the same timeline: its shots\n"
    "                      as a second track with the disagreements marked, its\n"
    "                      cameras in another color\n"
    "  --map PATH.bsp      a height map of the map's world as the backdrop, traced\n"
    "                      straight down every 16 units (32 on large maps), and\n"
    "                      the rig metrics' traces (without: untraced)\n"
    "  --speed U           the rig speed limit in units per second (default 600)\n"
    "  --turn D            the rig turn limit in degrees per second (default 120)\n"
    "  --game DIR          the tf directory the static props' models are read from\n"
    "                      (default DIRECTOR_GAME, else the TF2 client's), as replay\n"
    "  --no-props          the map without its static props\n"
    "  -o, --output PATH   the page (default: REPLAY's file name plus .html in the\n"
    "                      current directory)\n",
    RunView,
};

}  // namespace lab
