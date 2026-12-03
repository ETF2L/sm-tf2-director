// Copyright 2026 ETF2L Contributors, Dave
//
// tf2-director bake: a demo with the director's cut in it.
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <limits>
#include <string>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#else
#include <unistd.h>
#endif

#include "lab/args.h"
#include "lab/commands.h"
#include "lab/demo_bake.h"
#include "lab/error.h"
#include "lab/log_file.h"
#include "lab/replay.h"

namespace lab {

namespace {

// The timeline next to the demo: DEMO without .dem, plus .timeline.jsonl.
std::string TimelineNextTo(const std::string &demoPath) {
	std::filesystem::path path(demoPath);
	path.replace_extension(".timeline.jsonl");
	return path.string();
}

// Creates a new file from a name pattern ending in XXXXXX, replaced in place
// by a name nobody used before: a regular file only we can write that nobody
// else could have placed there before (a symlink to their file of a
// guessable name). Returns false with errno set when it cannot.
bool CreateUniqueFile(std::vector<char> &name) {
#ifdef _WIN32
	if (_mktemp_s(name.data(), name.size()) != 0) {
		return false;
	}
	int descriptor = -1;
	if (_sopen_s(&descriptor, name.data(), _O_CREAT | _O_EXCL | _O_RDWR | _O_BINARY, _SH_DENYNO,
	             _S_IREAD | _S_IWRITE) != 0) {
		return false;
	}
	_close(descriptor);
#else
	int descriptor = mkstemp(name.data());
	if (descriptor < 0) {
		return false;
	}
	close(descriptor);
#endif
	return true;
}

// A new file of the temporary directory, removed with the object. On POSIX
// systems the sticky temporary directory keeps others from replacing it, on
// Windows the user's own temporary directory does.
class ScratchFile {
public:
	explicit ScratchFile(const std::string &prefix) {
		std::string pattern = (std::filesystem::temp_directory_path() / (prefix + "XXXXXX")).string();
		std::vector<char> name(pattern.begin(), pattern.end());
		name.push_back('\0');
		if (!CreateUniqueFile(name)) {
			throw LabError("cannot create " + pattern + ": " + std::strerror(errno));
		}
		path_ = name.data();
	}
	~ScratchFile() { std::remove(path_.c_str()); }
	ScratchFile(const ScratchFile &) = delete;
	ScratchFile &operator=(const ScratchFile &) = delete;

	const std::string &Path() const { return path_; }

private:
	std::string path_;
};

// The replay of the timeline, read back from a scratch file.
LogFile ReplayTimeline(const std::string &timelinePath, const Args &args) {
	ScratchFile scratch("tf2-director-bake-");
	ReplayOptions options;
	options.timelinePath = timelinePath;
	options.mapPath = args.Value("map").value_or("");
	options.props = !args.Has("no-props");
	options.gameDirectory = args.Value("game").value_or(DefaultGameDirectory());
	options.settings.plannedRigs = !args.Has("causal");
	options.outputPath = scratch.Path();
	RunReplay(options);
	return ReadLogFile(scratch.Path());
}

// The last broadcast tick to bake: --seconds after the replay's first one,
// else every tick.
int LastTickToBake(const Args &args, const LogFile &replay) {
	if (!args.Value("seconds")) {
		return std::numeric_limits<int>::max();
	}
	double seconds = args.Number("seconds", 0.0);
	if (!(seconds > 0.0)) {
		throw LabError("--seconds needs a number of seconds above 0, not " + *args.Value("seconds"));
	}
	return ClampedTick(FirstTickOf(replay) + std::trunc(seconds / TickIntervalOf({&replay})));
}

double SecondsSince(std::chrono::steady_clock::time_point start) {
	return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

int RunBake(const std::vector<std::string> &words) {
	Args args = Args::Parse(words, {{"causal", "no-props", "no-check", "quiet"},
	                                {"output", "timeline", "replay", "map", "game", "seconds"},
	                                {{"o", "output"}, {"q", "quiet"}}});
	if (args.Positional().size() != 1) {
		throw LabError("bake takes one DEMO (see tf2-director bake --help)");
	}
	std::optional<std::string> outputPath = args.Value("output");
	if (!outputPath) {
		throw LabError("bake needs -o OUT.dem");
	}
	const std::string &demoPath = args.Positional()[0];
	if (std::filesystem::exists(*outputPath) && std::filesystem::equivalent(demoPath, *outputPath)) {
		throw LabError("bake does not write over its input demo");
	}
	auto started = std::chrono::steady_clock::now();

	LogFile replay = args.Value("replay") ? ReadLogFile(*args.Value("replay"))
	                                      : ReplayTimeline(args.Value("timeline").value_or(TimelineNextTo(demoPath)), args);
	const bool planned = !args.Has("causal");
	const int lastTick = LastTickToBake(args, replay);

	std::vector<uint8_t> demo = ReadBinaryFile(demoPath);
	DemoLayout layout = ScanDemo(demo);
	BakePlan plan = PlanBake(replay, {planned, lastTick, layout.highestEntity + 1});
	BakeResult baked = BakeDemo(demo, plan, layout);
	WriteBinaryFile(*outputPath, baked.demo);
	const bool quiet = args.Has("quiet");
	if (!quiet) {
		std::printf("baked %d shots (%d director events in %d frames) and %zu rigs into %s (%zu bytes, %d frames "
		            "changed, %d rig entity entries)\n",
		            plan.shots, baked.eventsInserted, baked.framesInserted, plan.rigs.size(), outputPath->c_str(),
		            baked.demo.size(), baked.framesChanged, baked.entityEntries);
		for (const BakedRig &rig : plan.rigs) {
			std::printf("  rig %d: camera entity %d, look entity %d, %zu poses\n", rig.rig, rig.entities.camera,
			            rig.entities.look, rig.track.Poses().size());
		}
	}
	if (!args.Has("no-check")) {
		BakeCheck check = CheckBakedDemo(demo, baked.demo, plan, layout);
		if (!quiet) {
			std::printf("checked: %d frames as the original's, %d rig entity places (largest error %.3f units), %d "
			            "director events at their ticks\n",
			            check.frames, check.rigSamples, check.maxOriginError, check.events);
		}
	}
	if (!quiet) {
		std::printf("%.2fs\n", SecondsSince(started));
	}
	return 0;
}

}  // namespace

const Command kBakeCommand = {
    "bake",
    "writes a demo with the director's cut in it: rig entities and director events",
    "usage: tf2-director bake DEMO -o OUT.dem [--causal] [--timeline TIMELINE | --replay REPLAY.jsonl]\n"
    "                         [--map MAP.bsp] [--game DIR] [--no-props] [--seconds S] [--no-check] [-q]\n"
    "\n"
    "Replays the demo's timeline (default: DEMO with .timeline.jsonl in place of\n"
    ".dem, or --timeline; --replay takes a replay output instead) and writes the\n"
    "demo again with its cut in it, for a TF2 client with spec_autodirector 1:\n"
    "every rig a shot is on (and every planned rig 103-108 with poses, unless\n"
    "--causal) becomes a camera and a look entity, invisible CDynamicProp entities\n"
    "of the plugin's rig model at indices above every entity of the demo, moved\n"
    "every packet frame along the rig's poses; every shot becomes its hltv_chase\n"
    "and hltv_fixed events, in a frame of their own after the frames of its\n"
    "broadcast tick. Everything else stays as it was.\n"
    "\n"
    "--seconds bakes only the first S seconds of shots and rig moves. The baked\n"
    "demo is parsed back and compared with the original frame by frame unless\n"
    "--no-check. --causal, --map, --game and --no-props are replay's.\n",
    RunBake,
};

}  // namespace lab
