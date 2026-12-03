// Copyright 2026 ETF2L Contributors, Dave
#include "director/replay.h"

#include <cstdint>

namespace director {

bool IsReplayableSpan(const ReplayInfo &info, float tickInterval) {
	int64_t spanTicks = int64_t{info.lastTick} - int64_t{info.firstTick};
	return spanTicks <= int64_t{SecondsToTicks(kMaxReplaySeconds, tickInterval)};
}

ReplayResult RunReplay(Director &director, const std::string &timelinePath, const std::string &outputPath,
                       int serverTick, const World &world, ReplayRun &run) {
	run = ReplayRun{};
	if (!director.LoadTimeline(timelinePath, run.info)) {
		return ReplayResult::CannotRead;
	}
	if (!IsReplayableSpan(run.info, director.TickInterval())) {
		director.ResetStores();
		return ReplayResult::TooLong;
	}
	if (!director.Log().OpenAt(outputPath)) {
		director.ResetStores();
		return ReplayResult::CannotWrite;
	}
	director.SetServerTick(serverTick);

	float dt = static_cast<float>(kReplayRigStepTicks) * director.TickInterval();
	// The tick counts in 64 bits, so the last step past lastTick cannot overflow.
	for (int64_t tick = run.info.firstTick; tick <= run.info.lastTick; tick += kReplayRigStepTicks) {
		if (!director.StepRigs(static_cast<int>(tick), dt, world)) {
			continue;
		}
		run.rigSamples++;
		director.Log().WriteRigs(director.GetRigs(), static_cast<int>(tick));
	}

	run.cuts = director.DirectReplay(run.info.firstTick, run.info.lastTick, world);
	director.Log().Close();
	return director.Log().Failed() ? ReplayResult::CannotWrite : ReplayResult::Done;
}

}  // namespace director
