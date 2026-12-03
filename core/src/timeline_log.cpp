// Copyright 2026 ETF2L Contributors, Dave
#include "director/timeline_log.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <limits>

#include "yyjson.h"

namespace director {

namespace {

// ------------------------------------------------------------ reading

constexpr size_t kMapLength = 64;  // ReplayInfo.map

int ClampToInt(double value) {
	if (value >= 2147483647.0) {
		return std::numeric_limits<int>::max();
	}
	if (value <= -2147483648.0) {
		return std::numeric_limits<int>::min();
	}
	return static_cast<int>(value);
}

// StringToInt of the value's text: an integer as it is (saturated, as
// strtol), a decimal truncated toward zero, anything else 0.
int PawnIntValue(yyjson_val *value) {
	if (yyjson_is_uint(value)) {
		uint64_t number = yyjson_get_uint(value);
		return number > static_cast<uint64_t>(std::numeric_limits<int>::max()) ? std::numeric_limits<int>::max()
		                                                                       : static_cast<int>(number);
	}
	if (yyjson_is_sint(value)) {
		return ClampToInt(static_cast<double>(yyjson_get_sint(value)));
	}
	if (yyjson_is_real(value)) {
		return ClampToInt(std::trunc(yyjson_get_real(value)));
	}
	return 0;
}

// StringToFloat of the value's text: a number, anything else 0; a number
// beyond the float range 0 too, as converting it to float is undefined.
float PawnFloatValue(yyjson_val *value) {
	if (!yyjson_is_num(value)) {
		return 0.0f;
	}
	double number = yyjson_get_num(value);
	bool isFloat = std::fabs(number) <= static_cast<double>(std::numeric_limits<float>::max());
	return isFloat ? static_cast<float>(number) : 0.0f;
}

// The flat object of one log line, looked up as replay.inc's Json* stocks:
// each returns false without the key and leaves its value alone then.
class FlatLine {
public:
	explicit FlatLine(std::string_view line) : doc_(yyjson_read(line.data(), line.size(), 0)) {
		yyjson_val *root = doc_ ? yyjson_doc_get_root(doc_) : nullptr;
		root_ = yyjson_is_obj(root) ? root : nullptr;
	}
	~FlatLine() { yyjson_doc_free(doc_); }
	FlatLine(const FlatLine &) = delete;
	FlatLine &operator=(const FlatLine &) = delete;

	bool IsObject() const { return root_ != nullptr; }

	bool Int(const char *key, int &value) const {
		yyjson_val *found = Find(key);
		if (!found) {
			return false;
		}
		value = PawnIntValue(found);
		return true;
	}

	bool Float(const char *key, float &value) const {
		yyjson_val *found = Find(key);
		if (!found) {
			return false;
		}
		value = PawnFloatValue(found);
		return true;
	}

	bool Bool(const char *key, bool &value) const {
		yyjson_val *found = Find(key);
		if (!found) {
			return false;
		}
		value = yyjson_is_true(found);
		return true;
	}

	// A string value, cut to maxLength - 1 bytes as into a char[maxLength].
	bool String(const char *key, std::string &value, size_t maxLength) const {
		yyjson_val *found = Find(key);
		if (!yyjson_is_str(found)) {
			return false;
		}
		size_t length = yyjson_get_len(found);
		value.assign(yyjson_get_str(found), length < maxLength ? length : maxLength - 1);
		return true;
	}

	bool IntArray(const char *key, int *values, int count) const {
		yyjson_val *found = Find(key);
		if (!yyjson_is_arr(found)) {
			return false;
		}
		size_t size = yyjson_arr_size(found);
		for (size_t index = 0; index < static_cast<size_t>(count) && index < size; index++) {
			values[index] = PawnIntValue(yyjson_arr_get(found, index));
		}
		return true;
	}

	bool FloatArray(const char *key, float *values, int count) const {
		yyjson_val *found = Find(key);
		if (!yyjson_is_arr(found)) {
			return false;
		}
		size_t size = yyjson_arr_size(found);
		for (size_t index = 0; index < static_cast<size_t>(count) && index < size; index++) {
			values[index] = PawnFloatValue(yyjson_arr_get(found, index));
		}
		return true;
	}

private:
	yyjson_val *Find(const char *key) const { return root_ ? yyjson_obj_get(root_, key) : nullptr; }

	yyjson_doc *doc_;
	yyjson_val *root_ = nullptr;
};

bool LoadFact(const FlatLine &line, int tick, Timeline &timeline) {
	std::string kindName;
	FactKind kind;
	if (!line.String("kind", kindName, 16) || !FactKindFromName(kindName, kind)) {
		return false;
	}

	int actor = 0, affected = 0, amount = 0, point = 0, team = 0;
	line.Int("actor", actor);
	line.Int("affected", affected);
	line.Int("amount", amount);
	line.Int("point", point);
	line.Int("team", team);

	Fact fact;
	fact.Set(tick, kind, actor, affected, amount, point, team);
	line.Int("custom", fact.detail);
	timeline.Add(fact);
	return true;
}

bool IsLogCoordinate(float value) {
	return std::fabs(value) <= kMaxLogCoordinate;
}

// Takes value when it lies from lowest to highest, else maps it to lowest
// and counts it.
void KeepInRange(int &value, int lowest, int highest, int &ignoredValues) {
	if (value >= lowest && value <= highest) {
		return;
	}
	value = lowest;
	ignoredValues++;
}

bool LoadSample(const FlatLine &line, int tick, Snapshots &snapshots, int &ignoredValues) {
	int client = 0;
	if (!line.Int("client", client) || client < 1 || client > kMaxPlayers) {
		return false;
	}

	PlayerSample sample;
	sample.tick = tick;
	float origin[3] = {0.0f, 0.0f, 0.0f};
	line.FloatArray("origin", origin, 3);
	bool isOrigin = IsLogCoordinate(origin[0]) && IsLogCoordinate(origin[1]) && IsLogCoordinate(origin[2]);
	sample.origin = isOrigin ? Vec3{origin[0], origin[1], origin[2]} : Vec3{0.0f, 0.0f, 0.0f};
	ignoredValues += isOrigin ? 0 : 1;
	line.Int("health", sample.health);
	line.Int("team", sample.team);
	KeepInRange(sample.team, kTeamUnassigned, kTeamBlue, ignoredValues);
	line.Int("class", sample.playerClass);
	KeepInRange(sample.playerClass, kClassUnknown, kClassEngineer, ignoredValues);
	line.Bool("alive", sample.alive);
	line.Int("healers", sample.healers);
	line.Float("uber", sample.uberCharge);
	// Logs written before angles and ground were sampled read as standing still on the ground.
	line.FloatArray("angles", sample.angles, 2);
	sample.onGround = true;
	line.Bool("ground", sample.onGround);

	snapshots.Add(client, sample);
	return true;
}

bool LoadObjective(const FlatLine &line, int tick, Objective &objective, int &ignoredValues) {
	ObjectiveSample sample;
	sample.tick = tick;
	line.Int("contested", sample.contestedPoint);
	line.Int("frontline", sample.frontlinePoint);
	line.Bool("round_active", sample.roundActive);
	line.IntArray("owners", sample.owners, kMaxControlPoints);
	line.IntArray("capping", sample.cappingTeams, kMaxControlPoints);

	ParsedObjectiveSample parsed = ParseObjectiveSample(sample);
	ignoredValues += parsed.mapped;
	objective.AddSample(parsed.sample);
	return true;
}

// The recording line's delay and tick interval, each taken only within its
// range.
void LoadRecording(const FlatLine &line, ReplayInfo &info) {
	float delay = 0.0f;
	if (line.Float("delay", delay)) {
		bool isDelay = delay >= 0.0f && delay <= kMaxLogDelay;
		info.delay = isDelay ? delay : info.delay;
		info.ignoredValues += isDelay ? 0 : 1;
	}
	float tickInterval = 0.0f;
	if (line.Float("tick_interval", tickInterval)) {
		bool isTickInterval = tickInterval >= kMinLogTickInterval && tickInterval <= kMaxLogTickInterval;
		info.tickInterval = isTickInterval ? tickInterval : info.tickInterval;
		info.ignoredValues += isTickInterval ? 0 : 1;
	}
	line.String("map", info.map, kMapLength);
}

// ------------------------------------------------------------ writing

// TimelineLog_Write's body buffer: char[512].
constexpr size_t kBodyLength = 512;

// The pieces of a Format string, appended in order.
class PawnFormat {
public:
	PawnFormat &Text(const char *text) {
		body_ += text;
		return *this;
	}
	PawnFormat &Text(const std::string &text) {
		body_ += text;
		return *this;
	}
	PawnFormat &Int(int value) {
		body_ += std::to_string(value);
		return *this;
	}
	PawnFormat &Float(float value, int precision) {
		body_ += FormatPawnFloat(value, precision);
		return *this;
	}
	PawnFormat &Bool(bool value) {
		body_ += value ? "true" : "false";
		return *this;
	}

	// TimelineLog_Write: the body cut to its buffer, in braces.
	std::string Line() const {
		std::string body = body_.substr(0, kBodyLength - 1);
		return "{" + body + "}";
	}

private:
	std::string body_;
};

}  // namespace

void LoadReplayLine(std::string_view text, ReplayInfo &info, ReplayStores stores) {
	FlatLine line(text);
	if (!line.IsObject()) {
		return;
	}

	std::string type;
	if (!line.String("type", type, 16)) {
		return;
	}

	int tick = 0;
	if (!line.Int("tick", tick)) {
		return;
	}
	if (tick < 0 || tick > kMaxLogTick) {
		info.skippedLines++;
		return;
	}

	if (!info.hasTicks) {
		info.hasTicks = true;
		info.firstTick = tick;
		info.lastTick = tick;
	}
	info.firstTick = std::min(info.firstTick, tick);
	info.lastTick = std::max(info.lastTick, tick);

	if (type == "recording") {
		LoadRecording(line, info);
	} else if (type == "fact") {
		info.facts += LoadFact(line, tick, stores.timeline) ? 1 : 0;
	} else if (type == "sample") {
		info.samples += LoadSample(line, tick, stores.snapshots, info.ignoredValues) ? 1 : 0;
	} else if (type == "objective") {
		info.objectives += LoadObjective(line, tick, stores.objective, info.ignoredValues) ? 1 : 0;
	}
}

bool LoadReplayFile(const std::string &path, ReplayInfo &info, ReplayStores stores) {
	std::ifstream file(path, std::ios::binary);
	if (!file) {
		return false;
	}

	info = ReplayInfo{};
	std::string line;
	while (std::getline(file, line)) {
		LoadReplayLine(line, info, stores);
	}
	return true;
}

// A port of SourceMod's AddFloat (core/logic/sprintf.cpp) without width and
// flags: digits by truncation in double arithmetic, at most 16 significant
// digits, then zeros.
std::string FormatPawnFloat(float value, int precision) {
	double remaining = value;
	if (std::isnan(remaining)) {
		return "NaN";
	}
	if (std::isinf(remaining)) {
		// SourceMod writes garbage for infinities; never in a director log.
		return remaining < 0 ? "-inf" : "inf";
	}
	if (precision < 0) {
		precision = 6;
	}

	std::string text;
	if (remaining < 0) {
		remaining = -remaining;
		text += '-';
	}

	int digits = remaining > 0 ? static_cast<int>(std::log10(remaining)) + 1 : 1;
	if (digits < 1) {
		digits = 1;
	}

	const int kMaxSignificantDigits = 16;
	int significantDigits = 0;
	double place = std::pow(10.0, digits - 1);
	while (digits--) {
		if (++significantDigits > kMaxSignificantDigits) {
			text += '0';
			continue;
		}
		int digit = static_cast<int>(remaining / place);
		text += static_cast<char>('0' + digit);
		remaining -= digit * place;
		place *= 0.1;
	}

	if (precision) {
		text += '.';
	}

	place = std::pow(10.0, precision);
	remaining *= place;
	while (precision--) {
		if (++significantDigits > kMaxSignificantDigits) {
			text += '0';
			continue;
		}
		place *= 0.1;
		int digit = static_cast<int>(remaining / place);
		text += static_cast<char>('0' + digit);
		remaining -= digit * place;
	}
	return text;
}

std::string ShotLine(const Shot &shot, int serverTick, int broadcastTick, float score, int eventTick, int camera,
                     bool extend) {
	return PawnFormat()
	    .Text("\"type\":\"shot\",\"tick\":").Int(serverTick)
	    .Text(",\"broadcast_tick\":").Int(broadcastTick)
	    .Text(",\"kind\":\"").Text(ShotKindName(shot.kind))
	    .Text("\",\"target\":").Int(shot.target)
	    .Text(",\"target2\":").Int(shot.target2)
	    .Text(",\"camera\":").Int(camera)
	    .Text(",\"rig\":").Int(shot.rig)
	    .Text(",\"position\":[").Float(shot.position.x, 0)
	    .Text(",").Float(shot.position.y, 0)
	    .Text(",").Float(shot.position.z, 0)
	    .Text("],\"angles\":[").Float(shot.angles.x, 0)
	    .Text(",").Float(shot.angles.y, 0)
	    .Text("],\"fov\":").Float(shot.fov, 0)
	    .Text(",\"duration\":").Float(shot.duration, 2)
	    .Text(",\"reason\":\"").Text(shot.reason)
	    .Text("\",\"score\":").Float(score, 1)
	    .Text(",\"event_tick\":").Int(eventTick)
	    .Text(",\"extend\":").Bool(extend)
	    .Line();
}

std::string FactLine(const Fact &fact) {
	return PawnFormat()
	    .Text("\"type\":\"fact\",\"tick\":").Int(fact.tick)
	    .Text(",\"kind\":\"").Text(FactKindName(fact.kind))
	    .Text("\",\"actor\":").Int(fact.actor)
	    .Text(",\"affected\":").Int(fact.affected)
	    .Text(",\"amount\":").Int(fact.amount)
	    .Text(",\"point\":").Int(fact.point)
	    .Text(",\"team\":").Int(fact.team)
	    .Text(",\"custom\":").Int(fact.detail)
	    .Line();
}

std::string SampleLine(int client, const PlayerSample &sample) {
	return PawnFormat()
	    .Text("\"type\":\"sample\",\"tick\":").Int(sample.tick)
	    .Text(",\"client\":").Int(client)
	    .Text(",\"origin\":[").Float(sample.origin.x, 0)
	    .Text(",").Float(sample.origin.y, 0)
	    .Text(",").Float(sample.origin.z, 0)
	    .Text("],\"health\":").Int(sample.health)
	    .Text(",\"team\":").Int(sample.team)
	    .Text(",\"class\":").Int(sample.playerClass)
	    .Text(",\"alive\":").Bool(sample.alive)
	    .Text(",\"healers\":").Int(sample.healers)
	    .Text(",\"uber\":").Float(sample.uberCharge, 2)
	    .Text(",\"angles\":[").Float(sample.angles[0], 1)
	    .Text(",").Float(sample.angles[1], 1)
	    .Text("],\"ground\":").Bool(sample.onGround)
	    .Line();
}

std::string ObjectiveLine(const ObjectiveSample &sample) {
	PawnFormat format;
	format.Text("\"type\":\"objective\",\"tick\":").Int(sample.tick)
	    .Text(",\"contested\":").Int(sample.contestedPoint)
	    .Text(",\"frontline\":").Int(sample.frontlinePoint)
	    .Text(",\"round_active\":").Bool(sample.roundActive)
	    .Text(",\"owners\":[");
	for (int index = 0; index < kMaxControlPoints; index++) {
		format.Text(index == 0 ? "" : ",").Int(sample.owners[index]);
	}
	format.Text("],\"capping\":[");
	for (int index = 0; index < kMaxControlPoints; index++) {
		format.Text(index == 0 ? "" : ",").Int(sample.cappingTeams[index]);
	}
	return format.Text("]").Line();
}

std::string RigLine(int tick, int rig, const RigSample &sample) {
	return RigLine(tick, rig, sample, 0);
}

std::string RigLine(int tick, int rig, const RigSample &sample, int precision) {
	return PawnFormat()
	    .Text("\"type\":\"rig\",\"tick\":").Int(tick)
	    .Text(",\"rig\":").Int(rig)
	    .Text(",\"origin\":[").Float(sample.origin.x, precision)
	    .Text(",").Float(sample.origin.y, precision)
	    .Text(",").Float(sample.origin.z, precision)
	    .Text("],\"look\":[").Float(sample.look.x, precision)
	    .Text(",").Float(sample.look.y, precision)
	    .Text(",").Float(sample.look.z, precision)
	    .Text("],\"usable\":").Bool(sample.usable)
	    .Text(",\"jumped\":").Bool(sample.jumped)
	    .Text(",\"cause\":").Int(static_cast<int>(sample.jumpCause))
	    .Line();
}

std::vector<std::string> RigLines(const Rigs &rigs, int tick) {
	std::vector<std::string> lines;
	for (int rig = 0; rig < kRigCount; rig++) {
		RigSample sample;
		if (!rigs.GetAt(rig, tick, sample) || sample.tick != tick) {
			continue;
		}
		lines.push_back(RigLine(tick, rig, sample));
	}
	return lines;
}

std::string RecordingLine(int tick, float delay, float tickInterval, const std::string &map, const std::string &file) {
	return PawnFormat()
	    .Text("\"type\":\"recording\",\"tick\":").Int(tick)
	    .Text(",\"delay\":").Float(delay, 1)
	    .Text(",\"tick_interval\":").Float(tickInterval, 6)
	    .Text(",\"map\":\"").Text(map)
	    .Text("\",\"file\":\"").Text(file)
	    .Text("\"")
	    .Line();
}

bool TimelineLogWriter::OpenAt(const std::string &path) {
	Close();
	failed_ = false;
	file_ = std::fopen(path.c_str(), "wb");
	return file_ != nullptr;
}

void TimelineLogWriter::Close() {
	if (file_ == nullptr) {
		return;
	}
	// The buffered rest goes out here: a full disk may show only now.
	failed_ = std::fclose(file_) != 0 || failed_;
	file_ = nullptr;
}

void TimelineLogWriter::WriteLine(const std::string &line) {
	if (file_ == nullptr) {
		return;
	}
	bool isWritten = std::fwrite(line.data(), 1, line.size(), file_) == line.size();
	isWritten = std::fputc('\n', file_) != EOF && isWritten;
	failed_ = failed_ || !isWritten;
}

void TimelineLogWriter::WriteShot(const Shot &shot, int serverTick, int broadcastTick, float score, int eventTick,
                                  int camera, bool extend) {
	WriteLine(ShotLine(shot, serverTick, broadcastTick, score, eventTick, camera, extend));
}

void TimelineLogWriter::WriteFact(const Fact &fact) { WriteLine(FactLine(fact)); }

void TimelineLogWriter::WriteSample(int client, const PlayerSample &sample) { WriteLine(SampleLine(client, sample)); }

void TimelineLogWriter::WriteObjective(const ObjectiveSample &sample) { WriteLine(ObjectiveLine(sample)); }

void TimelineLogWriter::WriteRigs(const Rigs &rigs, int tick) {
	if (file_ == nullptr) {
		return;
	}
	for (const std::string &line : RigLines(rigs, tick)) {
		WriteLine(line);
	}
}

}  // namespace director
