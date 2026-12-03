// Copyright 2026 ETF2L Contributors, Dave
//
// WriteDemoTimeline: the two passes over the demo.
#include "lab/demo_timeline.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <utility>

#include "lab/error.h"

namespace lab {

namespace {

// The ticks of the demo to write, both inclusive.
struct Window {
	int64_t from = 0;
	int64_t to = std::numeric_limits<int64_t>::max();

	// The offsets are rounded in float, as the Rust tool computed them, and
	// end at the int range: every tick of a demo lies within it.
	static Window Of(int firstTick, float tickInterval, const TimelineOptions &options) {
		bool hasSeconds = options.fromSeconds || options.toSeconds;
		if (hasSeconds && !(std::isfinite(tickInterval) && tickInterval > 0.0f)) {
			throw LabError("the demo's tick interval " + std::to_string(tickInterval) +
			               " gives no ticks for --from-seconds or --to-seconds");
		}
		auto offset = [tickInterval](float seconds) {
			constexpr float kBeyondEveryTick = 2147483648.0f;  // 2^31
			return static_cast<int64_t>(std::clamp(std::round(seconds / tickInterval), 0.0f, kBeyondEveryTick));
		};
		Window window;
		window.from = firstTick + (options.fromSeconds ? offset(*options.fromSeconds) : 0);
		if (options.toSeconds) {
			window.to = firstTick + offset(*options.toSeconds);
		}
		return window;
	}

	bool Contains(int tick) const { return tick >= from && tick <= to; }
};

void RequireValid(const TimelineOptions &options) {
	if (options.intervalTicks < 1) {
		throw LabError("--interval-ticks must be 1 or more");
	}
	for (const std::optional<float> &seconds : {options.fromSeconds, options.toSeconds}) {
		if (seconds && (!std::isfinite(*seconds) || *seconds < 0.0f)) {
			throw LabError("seconds must be zero or more");
		}
	}
	if (options.fromSeconds && options.toSeconds && *options.toSeconds < *options.fromSeconds) {
		throw LabError("--to-seconds is before --from-seconds");
	}
}

EventSources FindEventSources(const tfdemo::Bytes &demo) {
	EventSources sources;
	ReadTimelinePackets(demo, false, [&sources](const TimelinePacket &packet) {
		for (const tfdemo::GameEvent &event : packet.events) {
			sources.Note(event);
		}
		return true;
	});
	return sources;
}

// The second pass: facts as they happen and samples each interval.
class TimelineWriter {
public:
	TimelineWriter(std::FILE *out, const TimelineOptions &options, EventSources sources)
	    : out_(out), options_(options) {
		summary_.sources = sources;
	}

	bool Packet(const TimelinePacket &packet) {
		if (!window_) {
			window_ = Window::Of(packet.tick, packet.tickInterval, options_);
		}
		if (packet.tick > window_->to) {
			return false;
		}
		summary_.tickInterval = packet.tickInterval;
		summary_.players = packet.roster.Seen();

		const TimelineMoment *before = previous_ ? &*previous_ : nullptr;
		std::vector<TimelineFact> facts =
		    FactsFromEvents(packet.events, packet.roster, summary_.sources, before, packet.moment);
		for (TimelineFact &fact : FactsFromChanges(summary_.sources, before, packet.moment)) {
			facts.push_back(std::move(fact));
		}

		if (window_->Contains(packet.tick)) {
			WriteRecordingOnce(packet);
			for (const TimelineFact &fact : facts) {
				WriteLine(FactLine(packet.tick, fact));
				++summary_.facts[fact.kind];
			}
			if (!nextSampleTick_ || packet.tick >= *nextSampleTick_) {
				WriteSamples(packet.tick, packet.moment);
				nextSampleTick_ = packet.tick + options_.intervalTicks;
			}
			summary_.lastTick = packet.tick;
		}

		previous_ = packet.moment;
		return true;
	}

	TimelineSummary Finish() {
		if (!wroteRecording_) {
			throw LabError("nothing to write: the demo has no ticks in the chosen range");
		}
		if (std::fflush(out_) != 0) {
			throw LabError("cannot write the timeline");
		}
		return std::move(summary_);
	}

private:
	void WriteRecordingOnce(const TimelinePacket &packet) {
		if (wroteRecording_) {
			return;
		}
		wroteRecording_ = true;
		summary_.firstTick = packet.tick;
		summary_.map = packet.map;
		WriteLine(RecordingLine(packet.tick, packet.tickInterval, packet.map, options_.fileName));
	}

	// The objective first, then the players by client, as the plugin does.
	void WriteSamples(int tick, const TimelineMoment &moment) {
		WriteLine(ObjectiveLine(tick, moment.objective));
		++summary_.objectives;
		for (const auto &[client, player] : moment.players) {
			WriteLine(SampleLine(tick, player));
			++summary_.samples;
		}
	}

	void WriteLine(const std::string &line) {
		if (std::fwrite(line.data(), 1, line.size(), out_) != line.size() || std::fputc('\n', out_) == EOF) {
			throw LabError("cannot write the timeline");
		}
	}

	std::FILE *out_;
	const TimelineOptions &options_;
	std::optional<Window> window_;
	std::optional<TimelineMoment> previous_;
	std::optional<int> nextSampleTick_;
	bool wroteRecording_ = false;
	TimelineSummary summary_;
};

}  // namespace

TimelineSummary WriteDemoTimeline(const tfdemo::Bytes &demo, const TimelineOptions &options, std::FILE *out) {
	RequireValid(options);
	TimelineWriter writer(out, options, FindEventSources(demo));
	ReadTimelinePackets(demo, true, [&writer](const TimelinePacket &packet) { return writer.Packet(packet); });
	return writer.Finish();
}

}  // namespace lab
