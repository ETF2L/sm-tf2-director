// Copyright 2026 ETF2L Contributors, Dave
#include "lab/rig_metrics.h"

#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <optional>

#include "director/planned_scene.h"
#include "director/rigs.h"
#include "lab/error.h"
#include "lab/printf_format.h"

namespace lab {

namespace {

// Longer between two samples of a rig: it did not run in between.
constexpr double kMaxSegmentSeconds = 1.5;
// The hull the camera is traced with, half its size.
constexpr float kCameraHull = 4.0f;
// The eyes above a player's origin, as the follow rig takes them.
constexpr double kEyeAboveOrigin = director::kRigViewHeight - 4.0f;
constexpr double kDegreesPerRadian = 180.0 / 3.14159265358979323846;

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

using Point = std::array<double, 3>;

director::Vec3 ToVec3(const Point &point) {
	return {static_cast<float>(point[0]), static_cast<float>(point[1]), static_cast<float>(point[2])};
}

double DistanceBetween(const Point &a, const Point &b) {
	double x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
	return std::sqrt(x * x + y * y + z * z);
}

// The unit direction from a to b, zero when they are the same point.
Point DirectionOf(const Point &from, const Point &to) {
	double length = DistanceBetween(from, to);
	if (length == 0.0) {
		return {0.0, 0.0, 0.0};
	}
	return {(to[0] - from[0]) / length, (to[1] - from[1]) / length, (to[2] - from[2]) / length};
}

// The angle between two unit directions in degrees; 0 when one is zero.
double DegreesBetween(const Point &a, const Point &b) {
	double cx = a[1] * b[2] - a[2] * b[1], cy = a[2] * b[0] - a[0] * b[2], cz = a[0] * b[1] - a[1] * b[0];
	double dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
	return std::atan2(std::sqrt(cx * cx + cy * cy + cz * cz), dot) * kDegreesPerRadian;
}

// Where one rig shot is on air: [start, end) in broadcast ticks.
struct AirSpan {
	int start = 0;
	int end = 0;
	int target = 0;
};

// Each rig shot from its broadcast tick for its duration, until the next
// shot starts; by rig, in tick order.
std::map<int, std::vector<AirSpan>> AirSpansByRig(std::vector<ShotEntry> shots, double interval) {
	std::stable_sort(shots.begin(), shots.end(),
	                 [](const ShotEntry &a, const ShotEntry &b) { return a.broadcastTick < b.broadcastTick; });
	std::map<int, std::vector<AirSpan>> spans;
	for (size_t index = 0; index < shots.size(); index++) {
		const ShotEntry &shot = shots[index];
		if (shot.kind != "rig") {
			continue;
		}
		int end = ClampedTick(shot.broadcastTick + std::round(shot.duration / interval));
		if (index + 1 < shots.size()) {
			end = std::min(end, shots[index + 1].broadcastTick);
		}
		if (end > shot.broadcastTick) {
			spans[shot.rig].push_back({shot.broadcastTick, end, shot.target});
		}
	}
	return spans;
}

// The ticks of [from, to) on air.
double AirTicksWithin(const std::vector<AirSpan> &spans, double from, double to) {
	auto span = std::upper_bound(spans.begin(), spans.end(), from,
	                             [](double tick, const AirSpan &air) { return tick < air.end; });
	double ticks = 0.0;
	for (; span != spans.end() && span->start < to; ++span) {
		ticks += std::max(0.0, std::min<double>(span->end, to) - std::max<double>(span->start, from));
	}
	return ticks;
}

// The span on air at tick, or null.
const AirSpan *AirSpanAt(const std::vector<AirSpan> &spans, int tick) {
	auto span = std::upper_bound(spans.begin(), spans.end(), tick,
	                             [](int value, const AirSpan &air) { return value < air.end; });
	return span != spans.end() && span->start <= tick ? &*span : nullptr;
}

// A client's eyes at tick, interpolated between its samples while alive.
std::optional<Point> EyeAt(const RigMetricsInput &input, int client, int tick) {
	auto found = input.subjects.find(client);
	if (found == input.subjects.end() || found->second.empty()) {
		return std::nullopt;
	}
	const std::vector<SubjectSample> &samples = found->second;
	auto after = std::lower_bound(samples.begin(), samples.end(), tick,
	                              [](const SubjectSample &sample, int value) { return sample.tick < value; });
	std::optional<Point> origin;
	if (after != samples.end() && after->tick == tick) {
		if (after->alive) {
			origin = after->origin;
		}
	} else if (after != samples.begin() && after != samples.end()) {
		const SubjectSample &before = *(after - 1);
		bool isClose = (after->tick - before.tick) * input.interval <= kMaxSegmentSeconds;
		if (isClose && before.alive && after->alive) {
			double share = static_cast<double>(tick - before.tick) / (after->tick - before.tick);
			origin = Point{};
			for (size_t axis = 0; axis < 3; axis++) {
				(*origin)[axis] = before.origin[axis] + (after->origin[axis] - before.origin[axis]) * share;
			}
		}
	}
	if (origin) {
		(*origin)[2] += kEyeAboveOrigin;
	}
	return origin;
}

struct WeightedValue {
	double value = 0.0;
	double weight = 0.0;
};

Spread SpreadOf(std::vector<WeightedValue> values) {
	values.erase(std::remove_if(values.begin(), values.end(), [](const WeightedValue &v) { return v.weight <= 0.0; }),
	             values.end());
	if (values.empty()) {
		return {};
	}
	std::sort(values.begin(), values.end(),
	          [](const WeightedValue &a, const WeightedValue &b) { return a.value < b.value; });
	double total = 0.0;
	for (const WeightedValue &value : values) {
		total += value.weight;
	}
	auto quantile = [&values, total](double share) {
		double sum = 0.0;
		for (const WeightedValue &value : values) {
			sum += value.weight;
			if (sum >= share * total) {
				return value.value;
			}
		}
		return values.back().value;
	};
	return {quantile(0.5), quantile(0.95), values.back().value};
}

// Consecutive segments over a limit, counted once per stretch.
class ViolationCounter {
public:
	void Add(bool isOver, double seconds) {
		if (!isOver) {
			isInStretch_ = false;
			return;
		}
		violations_.count += isInStretch_ ? 0 : 1;
		violations_.seconds += seconds;
		isInStretch_ = true;
	}
	void Break() { isInStretch_ = false; }
	const Violations &Result() const { return violations_; }

private:
	Violations violations_;
	bool isInStretch_ = false;
};

// The segments of one scope as they come, rig after rig.
class MotionAccumulator {
public:
	explicit MotionAccumulator(const RigLimits &limits) : limits_(limits) {}

	void AddSegment(double seconds, double speed, double lookSpeed, double turnRate) {
		if (seconds <= 0.0) {
			Break();
			return;
		}
		motion_.seconds += seconds;
		speeds_.push_back({speed, seconds});
		lookSpeeds_.push_back({lookSpeed, seconds});
		turnRates_.push_back({turnRate, seconds});
		bool isOverSpeed = speed > limits_.speed, isOverTurn = turnRate > limits_.turn;
		overSpeed_.Add(isOverSpeed, seconds);
		overTurn_.Add(isOverTurn, seconds);
		overEither_.Add(isOverSpeed || isOverTurn, seconds);
	}
	void AddAcceleration(double seconds, double acceleration) { accelerations_.push_back({acceleration, seconds}); }
	void AddJump(int cause) {
		motion_.jumps++;
		motion_.jumpsByCause[cause]++;
	}
	// A gap, a jump or another rig: the next segment starts a new stretch.
	void Break() {
		overSpeed_.Break();
		overTurn_.Break();
		overEither_.Break();
	}

	RigMotion Result() const {
		RigMotion motion = motion_;
		motion.speed = SpreadOf(speeds_);
		motion.lookSpeed = SpreadOf(lookSpeeds_);
		motion.acceleration = SpreadOf(accelerations_);
		motion.turnRate = SpreadOf(turnRates_);
		motion.overSpeed = overSpeed_.Result();
		motion.overTurn = overTurn_.Result();
		motion.overEither = overEither_.Result();
		return motion;
	}

private:
	RigLimits limits_;
	RigMotion motion_;
	std::vector<WeightedValue> speeds_, lookSpeeds_, accelerations_, turnRates_;
	ViolationCounter overSpeed_, overTurn_, overEither_;
};

// The motion from one sample to the next of the same rig.
struct Segment {
	bool isValid = false;  // neither a gap nor a jump
	double fromTick = 0.0;
	double toTick = 0.0;
	double speed = 0.0;
	double lookSpeed = 0.0;
	double turnRate = 0.0;
	Point velocity{};
};

Segment SegmentBetween(const RigEntry &from, const RigEntry &to, double interval) {
	Segment segment;
	segment.fromTick = from.tick;
	segment.toTick = to.tick;
	double seconds = (to.tick - from.tick) * interval;
	if (to.jumped || seconds <= 0.0 || seconds > kMaxSegmentSeconds) {
		return segment;
	}
	segment.isValid = true;
	segment.speed = DistanceBetween(from.origin, to.origin) / seconds;
	segment.lookSpeed = DistanceBetween(from.look, to.look) / seconds;
	segment.turnRate =
	    DegreesBetween(DirectionOf(from.origin, from.look), DirectionOf(to.origin, to.look)) / seconds;
	for (size_t axis = 0; axis < 3; axis++) {
		segment.velocity[axis] = (to.origin[axis] - from.origin[axis]) / seconds;
	}
	return segment;
}

// Runs the traces of the world and counts them with their time.
class Tracer {
public:
	explicit Tracer(const director::World &world) : world_(world) {}

	bool IsInSolid(const Point &origin) { return Hull(origin, origin); }
	bool IsPathBlocked(const Point &from, const Point &to) { return Hull(from, to); }
	bool IsHidden(const Point &camera, const Point &eye) {
		auto started = std::chrono::steady_clock::now();
		bool isHit = world_.TraceRay(ToVec3(camera), ToVec3(eye), director::Mask::Visible).hit;
		Count(started);
		return isHit;
	}

	int Traces() const { return traces_; }
	double Seconds() const { return seconds_; }

private:
	bool Hull(const Point &from, const Point &to) {
		auto started = std::chrono::steady_clock::now();
		const director::Vec3 mins{-kCameraHull, -kCameraHull, -kCameraHull}, maxs{kCameraHull, kCameraHull, kCameraHull};
		bool isHit = world_.TraceHull(ToVec3(from), ToVec3(to), mins, maxs, director::Mask::SolidBrushOnly).hit;
		Count(started);
		return isHit;
	}
	void Count(std::chrono::steady_clock::time_point started) {
		traces_++;
		seconds_ += std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
	}

	const director::World &world_;
	int traces_ = 0;
	double seconds_ = 0.0;
};

const char *CauseName(int cause) {
	switch (cause) {
		case 0: return "none";
		case 1: return "start";
		case 2: return "scene";
		case 3: return "blocked";
		default: return nullptr;
	}
}

std::string JumpsText(const RigMotion &motion) {
	std::string text = Printf("%d", motion.jumps);
	if (motion.jumps == 0) {
		return text;
	}
	text += " (";
	bool isFirst = true;
	for (const auto &[cause, count] : motion.jumpsByCause) {
		const char *name = CauseName(cause);
		text += (isFirst ? "" : ", ") + (name ? std::string(name) : Printf("cause %d", cause)) + Printf(" %d", count);
		isFirst = false;
	}
	return text + ")";
}

std::string SpreadText(const Spread &spread) {
	return Printf("%.0f / %.0f / %.0f", spread.median, spread.p95, spread.max);
}

std::string PeakText(const Spread &spread) { return Printf("%.0f / %.0f", spread.p95, spread.max); }

std::string ViolationsText(const Violations &violations) {
	return Printf("%d, %.1fs", violations.count, violations.seconds);
}

yyjson_mut_val *SpreadJson(yyjson_mut_doc *doc, const Spread &spread) {
	yyjson_mut_val *object = yyjson_mut_obj(doc);
	yyjson_mut_obj_add_real(doc, object, "median", spread.median);
	yyjson_mut_obj_add_real(doc, object, "p95", spread.p95);
	yyjson_mut_obj_add_real(doc, object, "max", spread.max);
	return object;
}

yyjson_mut_val *ViolationsJson(yyjson_mut_doc *doc, const Violations &violations) {
	yyjson_mut_val *object = yyjson_mut_obj(doc);
	yyjson_mut_obj_add_int(doc, object, "count", violations.count);
	yyjson_mut_obj_add_real(doc, object, "seconds", violations.seconds);
	return object;
}

yyjson_mut_val *MotionJson(yyjson_mut_doc *doc, const RigMotion &motion) {
	yyjson_mut_val *object = yyjson_mut_obj(doc);
	yyjson_mut_obj_add_real(doc, object, "seconds", motion.seconds);
	yyjson_mut_obj_add_val(doc, object, "speed", SpreadJson(doc, motion.speed));
	yyjson_mut_obj_add_val(doc, object, "look_speed", SpreadJson(doc, motion.lookSpeed));
	yyjson_mut_obj_add_val(doc, object, "acceleration", SpreadJson(doc, motion.acceleration));
	yyjson_mut_obj_add_val(doc, object, "turn_rate", SpreadJson(doc, motion.turnRate));
	yyjson_mut_obj_add_int(doc, object, "jumps", motion.jumps);
	yyjson_mut_val *causes = yyjson_mut_obj_add_obj(doc, object, "jumps_by_cause");
	for (const auto &[cause, count] : motion.jumpsByCause) {
		const char *name = CauseName(cause);
		std::string key = name ? name : Printf("cause %d", cause);
		yyjson_mut_obj_add(causes, yyjson_mut_strcpy(doc, key.c_str()), yyjson_mut_int(doc, count));
	}
	yyjson_mut_obj_add_val(doc, object, "over_speed", ViolationsJson(doc, motion.overSpeed));
	yyjson_mut_obj_add_val(doc, object, "over_turn", ViolationsJson(doc, motion.overTurn));
	yyjson_mut_obj_add_val(doc, object, "over_either", ViolationsJson(doc, motion.overEither));
	return object;
}

}  // namespace

bool IsRidingRig(int rig) {
	return (rig >= 1 && rig <= director::kMaxPlayers) || rig == director::PlannedRigIndex(director::PlannedRigType::Follow);
}

RigMetricsInput RigMetricsInputOf(const LogFile &replay, const LogFile *timeline) {
	RigMetricsInput input;
	input.interval = timeline ? TickIntervalOf({&replay, timeline}) : TickIntervalOf({&replay});
	input.shots = replay.shots;
	for (const RigEntry &rig : replay.rigs) {
		input.rigs[rig.rig].push_back(rig);
	}
	for (auto &[index, rows] : input.rigs) {
		std::stable_sort(rows.begin(), rows.end(), [](const RigEntry &a, const RigEntry &b) { return a.tick < b.tick; });
	}
	if (!timeline) {
		return input;
	}
	for (const SampleEntry &sample : timeline->samples) {
		input.subjects[sample.client].push_back({sample.tick, sample.origin, sample.alive});
	}
	for (auto &[client, samples] : input.subjects) {
		std::stable_sort(samples.begin(), samples.end(),
		                 [](const SubjectSample &a, const SubjectSample &b) { return a.tick < b.tick; });
	}
	return input;
}

RigMetrics ComputeRigMetrics(const RigMetricsInput &input, const RigMetricsOptions &options) {
	if (input.interval <= 0.0) {
		throw LabError("rig metrics: the tick interval must be positive");
	}
	if (options.limits.speed <= 0.0 || options.limits.turn <= 0.0) {
		throw LabError("rig metrics: the speed and turn limits must be positive");
	}
	const double interval = input.interval;
	RigMetrics metrics;
	metrics.limits = options.limits;
	metrics.traced = options.world != nullptr;
	metrics.hasSubjects = !input.subjects.empty();
	std::optional<Tracer> tracer;
	if (options.world) {
		tracer.emplace(*options.world);
	}

	const std::map<int, std::vector<AirSpan>> spansByRig = AirSpansByRig(input.shots, interval);
	for (const auto &[rig, spans] : spansByRig) {
		for (const AirSpan &span : spans) {
			metrics.airSeconds += (span.end - span.start) * interval;
		}
	}

	MotionAccumulator onAir(options.limits), all(options.limits), onAirWorld(options.limits);
	const std::vector<AirSpan> noSpans;
	for (const auto &[rig, rows] : input.rigs) {
		auto spansOfRig = spansByRig.find(rig);
		const std::vector<AirSpan> &spans = spansOfRig == spansByRig.end() ? noSpans : spansOfRig->second;
		std::vector<RigSampleDetail> &details = metrics.details[rig];
		details.resize(rows.size());
		onAir.Break();
		all.Break();
		onAirWorld.Break();
		bool isWorld = !IsRidingRig(rig);
		Segment previous;
		for (size_t index = 0; index < rows.size(); index++) {
			const RigEntry &row = rows[index];
			RigSampleDetail &detail = details[index];
			const AirSpan *span = AirSpanAt(spans, row.tick);
			detail.onAir = span != nullptr;
			if (row.jumped) {
				all.AddJump(row.cause);
				if (span && span->start < row.tick) {
					onAir.AddJump(row.cause);
				}
			}

			Segment segment = index > 0 ? SegmentBetween(rows[index - 1], row, interval) : Segment{};
			if (segment.isValid) {
				detail.speed = segment.speed;
				detail.turnRate = segment.turnRate;
				all.AddSegment((segment.toTick - segment.fromTick) * interval, segment.speed, segment.lookSpeed,
				               segment.turnRate);
				onAir.AddSegment(AirTicksWithin(spans, segment.fromTick, segment.toTick) * interval, segment.speed,
				                 segment.lookSpeed, segment.turnRate);
				if (isWorld) {
					onAirWorld.AddSegment(AirTicksWithin(spans, segment.fromTick, segment.toTick) * interval,
					                      segment.speed, segment.lookSpeed, segment.turnRate);
				}
			} else {
				all.Break();
				onAir.Break();
				onAirWorld.Break();
			}
			if (segment.isValid && previous.isValid) {
				double fromMiddle = (previous.fromTick + previous.toTick) / 2.0;
				double toMiddle = (segment.fromTick + segment.toTick) / 2.0;
				double seconds = (toMiddle - fromMiddle) * interval;
				Point change{};
				for (size_t axis = 0; axis < 3; axis++) {
					change[axis] = segment.velocity[axis] - previous.velocity[axis];
				}
				double acceleration = DistanceBetween(change, {0.0, 0.0, 0.0}) / seconds;
				all.AddAcceleration(seconds, acceleration);
				onAir.AddAcceleration(AirTicksWithin(spans, fromMiddle, toMiddle) * interval, acceleration);
			}
			previous = segment;

			if (!span || !tracer) {
				continue;
			}
			// The sample's state holds until the next sample, or as long as
			// the segment before it when the rig stops after it.
			double holdTicks = segment.isValid ? segment.toTick - segment.fromTick : 0.0;
			if (index + 1 < rows.size() && (rows[index + 1].tick - row.tick) * interval <= kMaxSegmentSeconds) {
				holdTicks = rows[index + 1].tick - row.tick;
			}
			double holdSeconds = AirTicksWithin(spans, row.tick, row.tick + holdTicks) * interval;
			detail.traced = true;
			detail.inSolid = tracer->IsInSolid(row.origin);
			detail.pathBlocked = segment.isValid && tracer->IsPathBlocked(rows[index - 1].origin, row.origin);
			metrics.inSolidSeconds += detail.inSolid ? holdSeconds : 0.0;
			metrics.pathBlockedSeconds += detail.pathBlocked ? holdSeconds : 0.0;
			metrics.solidOrBlockedSeconds += detail.inSolid || detail.pathBlocked ? holdSeconds : 0.0;
			if (span->target <= 0) {
				continue;
			}
			std::optional<Point> eye = EyeAt(input, span->target, row.tick);
			if (!eye) {
				continue;
			}
			detail.subjectChecked = true;
			detail.subjectHidden = tracer->IsHidden(row.origin, *eye);
			metrics.subjectCheckedSeconds += holdSeconds;
			metrics.subjectHiddenSeconds += detail.subjectHidden ? holdSeconds : 0.0;
		}
	}
	metrics.onAir = onAir.Result();
	metrics.onAirWorld = onAirWorld.Result();
	metrics.all = all.Result();
	if (tracer) {
		metrics.traces = tracer->Traces();
		metrics.traceSeconds = tracer->Seconds();
	}
	return metrics;
}

std::vector<RigMetricRow> RigMetricRows(const RigMetrics &metrics) {
	const RigMotion &air = metrics.onAir, &all = metrics.all;
	auto traced = [&metrics](double seconds) { return metrics.traced ? Printf("%.1fs", seconds) : std::string("-"); };
	std::string hidden = metrics.traced && metrics.hasSubjects
	                         ? Printf("%.1fs of %.1fs", metrics.subjectHiddenSeconds, metrics.subjectCheckedSeconds)
	                         : "-";
	std::string traces = metrics.traced ? Printf("%d in %.3fs", metrics.traces, metrics.traceSeconds) : "-";
	return {
	    {"rig shots on air", Printf("%.1fs", metrics.airSeconds), "-"},
	    {"measured", Printf("%.1fs", air.seconds), Printf("%.1fs", all.seconds)},
	    {"camera speed u/s (med/p95/max)", SpreadText(air.speed), SpreadText(all.speed)},
	    {"look speed u/s (med/p95/max)", SpreadText(air.lookSpeed), SpreadText(all.lookSpeed)},
	    {"acceleration u/s2 (p95/max)", PeakText(air.acceleration), PeakText(all.acceleration)},
	    {"turn rate deg/s (p95/max)", PeakText(air.turnRate), PeakText(all.turnRate)},
	    {"jumps", JumpsText(air), JumpsText(all)},
	    {Printf("over %.0f u/s (count, time)", metrics.limits.speed), ViolationsText(air.overSpeed),
	     ViolationsText(all.overSpeed)},
	    {Printf("over %.0f deg/s (count, time)", metrics.limits.turn), ViolationsText(air.overTurn),
	     ViolationsText(all.overTurn)},
	    {"over either (count, time)", ViolationsText(air.overEither), ViolationsText(all.overEither)},
	    {"world rigs over either", ViolationsText(metrics.onAirWorld.overEither), "-"},
	    {"camera inside solid", traced(metrics.inSolidSeconds), "-"},
	    {"path blocked", traced(metrics.pathBlockedSeconds), "-"},
	    {"inside solid or blocked", traced(metrics.solidOrBlockedSeconds), "-"},
	    {"subject hidden (of checked)", hidden, "-"},
	    {"traces", traces, "-"},
	};
}

std::string FormatRigMetrics(const RigMetrics &metrics) {
	std::string text = Printf("  %-32s %-40s %s\n", "rigs", "on air", "all rigs");
	for (const RigMetricRow &row : RigMetricRows(metrics)) {
		text += Printf("  %-32s %-40s %s\n", row.label.c_str(), row.onAir.c_str(), row.all.c_str());
	}
	return text;
}

yyjson_mut_val *RigMetricsJson(yyjson_mut_doc *doc, const RigMetrics &metrics) {
	yyjson_mut_val *object = yyjson_mut_obj(doc);
	yyjson_mut_val *limits = yyjson_mut_obj_add_obj(doc, object, "limits");
	yyjson_mut_obj_add_real(doc, limits, "speed", metrics.limits.speed);
	yyjson_mut_obj_add_real(doc, limits, "turn", metrics.limits.turn);
	yyjson_mut_obj_add_real(doc, object, "air_seconds", metrics.airSeconds);
	yyjson_mut_obj_add_val(doc, object, "on_air", MotionJson(doc, metrics.onAir));
	yyjson_mut_obj_add_val(doc, object, "all", MotionJson(doc, metrics.all));
	yyjson_mut_obj_add_val(doc, object, "on_air_world", MotionJson(doc, metrics.onAirWorld));
	if (!metrics.traced) {
		yyjson_mut_obj_add_null(doc, object, "traced");
		return object;
	}
	yyjson_mut_val *traced = yyjson_mut_obj_add_obj(doc, object, "traced");
	yyjson_mut_obj_add_real(doc, traced, "inside_solid_seconds", metrics.inSolidSeconds);
	yyjson_mut_obj_add_real(doc, traced, "path_blocked_seconds", metrics.pathBlockedSeconds);
	yyjson_mut_obj_add_real(doc, traced, "solid_or_blocked_seconds", metrics.solidOrBlockedSeconds);
	yyjson_mut_obj_add_real(doc, traced, "subject_checked_seconds", metrics.subjectCheckedSeconds);
	yyjson_mut_obj_add_real(doc, traced, "subject_hidden_seconds", metrics.subjectHiddenSeconds);
	yyjson_mut_obj_add_int(doc, traced, "traces", metrics.traces);
	yyjson_mut_obj_add_real(doc, traced, "trace_seconds", metrics.traceSeconds);
	return object;
}

}  // namespace lab
