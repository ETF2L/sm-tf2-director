// Copyright 2026 ETF2L Contributors, Dave
#include "lab/log_file.h"

#include <cmath>
#include <fstream>
#include <limits>

#include "director/timeline_log.h"
#include "lab/error.h"
#include "yyjson.h"

namespace lab {

namespace {

// One parsed line; its getters throw with the file and line for a missing
// key or a value of the wrong type.
class LineObject {
public:
	LineObject(const std::string &line, const std::string &where)
	    : doc_(yyjson_read(line.data(), line.size(), 0)), where_(where) {
		yyjson_val *root = doc_ ? yyjson_doc_get_root(doc_) : nullptr;
		root_ = yyjson_is_obj(root) ? root : nullptr;
	}
	~LineObject() { yyjson_doc_free(doc_); }
	LineObject(const LineObject &) = delete;
	LineObject &operator=(const LineObject &) = delete;

	bool IsObject() const { return root_ != nullptr; }

	std::string Type() const {
		yyjson_val *type = yyjson_obj_get(root_, "type");
		return yyjson_is_str(type) ? std::string(yyjson_get_str(type), yyjson_get_len(type)) : std::string();
	}

	int Int(const char *key) const {
		yyjson_val *value = Require(key);
		if (!yyjson_is_int(value)) {
			throw Error(std::string("key ") + key + " is no integer");
		}
		bool isInt = yyjson_is_sint(value) ? yyjson_get_sint(value) >= std::numeric_limits<int>::min() &&
		                                         yyjson_get_sint(value) <= std::numeric_limits<int>::max()
		                                   : yyjson_get_uint(value) <= uint64_t{std::numeric_limits<int>::max()};
		if (!isInt) {
			throw Error(std::string("key ") + key + " is beyond the int range");
		}
		return static_cast<int>(yyjson_get_int(value));
	}

	// A tick of the log, which the library's reader takes within 0 to
	// director::kMaxLogTick.
	int Tick(const char *key) const {
		int tick = Int(key);
		if (tick < 0 || tick > director::kMaxLogTick) {
			throw Error(std::string("key ") + key + " is outside the ticks 0 to " +
			            std::to_string(director::kMaxLogTick));
		}
		return tick;
	}

	double Number(const char *key) const { return NumberOf(Require(key), key); }

	double TickInterval(const char *key) const {
		double interval = Number(key);
		if (!IsLogTickInterval(interval)) {
			throw Error(std::string("key ") + key + " is outside the tick intervals " +
			            std::to_string(director::kMinLogTickInterval) + " to " +
			            std::to_string(director::kMaxLogTickInterval));
		}
		return interval;
	}

	// A place in the world, every coordinate within
	// director::kMaxLogCoordinate of 0.
	std::array<double, 3> Position(const char *key) const {
		std::array<double, 3> position = Numbers<3>(key);
		for (double coordinate : position) {
			if (std::fabs(coordinate) > director::kMaxLogCoordinate) {
				throw Error(std::string("key ") + key + " lies beyond " +
				            std::to_string(static_cast<int>(director::kMaxLogCoordinate)) + " units of the origin");
			}
		}
		return position;
	}

	bool Bool(const char *key) const {
		yyjson_val *value = Require(key);
		if (!yyjson_is_bool(value)) {
			throw Error(std::string("key ") + key + " is no boolean");
		}
		return yyjson_get_bool(value);
	}

	std::string String(const char *key) const {
		yyjson_val *value = Require(key);
		if (!yyjson_is_str(value)) {
			throw Error(std::string("key ") + key + " is no string");
		}
		return std::string(yyjson_get_str(value), yyjson_get_len(value));
	}

	template <size_t N>
	std::array<double, N> Numbers(const char *key) const {
		yyjson_val *value = Require(key);
		if (!yyjson_is_arr(value) || yyjson_arr_size(value) != N) {
			throw Error(std::string("key ") + key + " is no array of " + std::to_string(N) + " numbers");
		}
		std::array<double, N> numbers{};
		for (size_t index = 0; index < N; index++) {
			numbers[index] = NumberOf(yyjson_arr_get(value, index), key);
		}
		return numbers;
	}

private:
	yyjson_val *Require(const char *key) const {
		yyjson_val *value = yyjson_obj_get(root_, key);
		if (!value) {
			throw Error(std::string("missing key ") + key);
		}
		return value;
	}

	double NumberOf(yyjson_val *value, const char *key) const {
		if (!yyjson_is_num(value)) {
			throw Error(std::string("key ") + key + " is no number");
		}
		return yyjson_get_num(value);
	}

	LabError Error(const std::string &message) const { return LabError(where_ + ": " + message); }

	yyjson_doc *doc_;
	yyjson_val *root_ = nullptr;
	std::string where_;
};

void ReadLine(const LineObject &line, LogFile &log) {
	std::string type = line.Type();
	if (type == "recording") {
		log.recordings.push_back({line.Tick("tick"), line.TickInterval("tick_interval"), line.Number("delay"),
		                          line.String("map")});
		return;
	}
	if (type == "shot") {
		ShotEntry shot;
		shot.tick = line.Int("tick");
		shot.broadcastTick = line.Tick("broadcast_tick");
		shot.kind = line.String("kind");
		shot.target = line.Int("target");
		shot.target2 = line.Int("target2");
		shot.camera = line.Int("camera");
		shot.rig = line.Int("rig");
		shot.position = line.Position("position");
		shot.angles = line.Numbers<2>("angles");
		shot.fov = line.Number("fov");
		shot.duration = line.Number("duration");
		shot.reason = line.String("reason");
		shot.score = line.Number("score");
		shot.eventTick = line.Tick("event_tick");
		shot.extend = line.Bool("extend");
		log.shots.push_back(std::move(shot));
		return;
	}
	if (type == "rig") {
		log.rigs.push_back({line.Tick("tick"), line.Int("rig"), line.Position("origin"), line.Position("look"),
		                    line.Bool("usable"), line.Bool("jumped"), line.Int("cause")});
		return;
	}
	if (type == "sample") {
		SampleEntry sample;
		sample.tick = line.Tick("tick");
		sample.client = line.Int("client");
		sample.origin = line.Position("origin");
		sample.health = line.Int("health");
		sample.team = line.Int("team");
		sample.playerClass = line.Int("class");
		sample.alive = line.Bool("alive");
		sample.yaw = line.Numbers<2>("angles")[1];
		log.samples.push_back(sample);
		return;
	}
	if (type == "fact") {
		log.facts.push_back({line.Tick("tick"), line.String("kind"), line.Int("actor"), line.Int("affected"),
		                     line.Int("amount"), line.Int("point"), line.Int("team")});
	}
}

}  // namespace

LogFile ReadLogFile(const std::string &path) {
	std::ifstream input(path, std::ios::binary);
	if (!input) {
		throw LabError(path + ": cannot be read");
	}
	LogFile log;
	log.path = path;
	std::string text;
	int lineNumber = 0;
	while (std::getline(input, text)) {
		lineNumber++;
		LineObject line(text, path + ":" + std::to_string(lineNumber));
		if (line.IsObject()) {
			ReadLine(line, log);
		}
	}
	if (input.bad()) {
		throw LabError(path + ": read failed");
	}
	return log;
}

double TickIntervalOf(const std::vector<const LogFile *> &files, double fallback) {
	double interval = fallback;
	for (const LogFile *file : files) {
		if (!file->recordings.empty()) {
			interval = file->recordings.back().tickInterval;
		}
	}
	return interval;
}

bool IsLogTickInterval(double interval) {
	// Within a float first, NaN not: the bounds are compared with the float
	// the library's reader reads.
	if (!(interval > 0.0 && interval < 1.0)) {
		return false;
	}
	float asRead = static_cast<float>(interval);
	return asRead >= director::kMinLogTickInterval && asRead <= director::kMaxLogTickInterval;
}

int ClampedTick(double tick) {
	if (std::isnan(tick)) {
		throw LabError("a tick that is no number");
	}
	if (tick <= static_cast<double>(std::numeric_limits<int>::min())) {
		return std::numeric_limits<int>::min();
	}
	if (tick >= static_cast<double>(std::numeric_limits<int>::max())) {
		return std::numeric_limits<int>::max();
	}
	return static_cast<int>(tick);
}

std::string BaseName(const std::string &path) {
	size_t slash = path.find_last_of("/\\");
	return slash == std::string::npos ? path : path.substr(slash + 1);
}

}  // namespace lab
