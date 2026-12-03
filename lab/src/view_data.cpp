// Copyright 2026 ETF2L Contributors, Dave
#include "lab/view_data.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <map>
#include <vector>

#include "lab/error.h"
#include "lab/json_text.h"
#include "lab/metrics.h"

namespace lab {

namespace {

// The facts the page marks.
bool IsMarkedFact(const std::string &kind) {
	return kind == "kill" || kind == "uber_deploy" || kind == "captured" || kind == "medic_death";
}

// A number written as an integer where it is one.
yyjson_mut_val *Number(yyjson_mut_doc *doc, double value) {
	if (value == std::floor(value) && std::fabs(value) < 1e9) {
		return yyjson_mut_int(doc, static_cast<int64_t>(value));
	}
	return yyjson_mut_real(doc, value);
}

// A number rounded to one decimal, as an integer where it is one.
yyjson_mut_val *Tenths(yyjson_mut_doc *doc, double value) { return Number(doc, std::round(value * 10.0) / 10.0); }

// Columns of numbers: one array per named column.
class Columns {
public:
	Columns(yyjson_mut_doc *doc, yyjson_mut_val *object, std::initializer_list<const char *> names) : doc_(doc) {
		for (const char *name : names) {
			columns_.push_back(yyjson_mut_obj_add_arr(doc, object, name));
		}
	}
	void Add(size_t column, yyjson_mut_val *value) { yyjson_mut_arr_append(columns_[column], value); }
	void AddInt(size_t column, int value) { Add(column, yyjson_mut_int(doc_, value)); }

private:
	yyjson_mut_doc *doc_;
	std::vector<yyjson_mut_val *> columns_;
};

void AddPlayers(yyjson_mut_doc *doc, yyjson_mut_val *root, const LogFile &timeline) {
	std::map<int, std::vector<const SampleEntry *>> byClient;
	for (const SampleEntry &sample : timeline.samples) {
		byClient[sample.client].push_back(&sample);
	}
	yyjson_mut_val *players = yyjson_mut_obj_add_arr(doc, root, "players");
	for (auto &[client, samples] : byClient) {
		std::stable_sort(samples.begin(), samples.end(),
		                 [](const SampleEntry *a, const SampleEntry *b) { return a->tick < b->tick; });
		yyjson_mut_val *player = yyjson_mut_arr_add_obj(doc, players);
		yyjson_mut_obj_add_int(doc, player, "client", client);
		Columns columns(doc, player, {"t", "x", "y", "z", "team", "cls", "alive", "hp", "yaw"});
		for (const SampleEntry *sample : samples) {
			columns.AddInt(0, sample->tick);
			columns.Add(1, Number(doc, std::round(sample->origin[0])));
			columns.Add(2, Number(doc, std::round(sample->origin[1])));
			columns.Add(3, Number(doc, std::round(sample->origin[2])));
			columns.AddInt(4, sample->team);
			columns.AddInt(5, sample->playerClass);
			columns.AddInt(6, sample->alive ? 1 : 0);
			columns.AddInt(7, sample->health);
			columns.Add(8, Number(doc, std::round(sample->yaw)));
		}
	}
}

void AddFacts(yyjson_mut_doc *doc, yyjson_mut_val *root, const LogFile &timeline) {
	yyjson_mut_val *facts = yyjson_mut_obj_add_arr(doc, root, "facts");
	for (const FactEntry &fact : timeline.facts) {
		if (!IsMarkedFact(fact.kind)) {
			continue;
		}
		yyjson_mut_val *entry = yyjson_mut_arr_add_arr(doc, facts);
		yyjson_mut_arr_add_int(doc, entry, fact.tick);
		yyjson_mut_arr_add_strcpy(doc, entry, fact.kind.c_str());
		yyjson_mut_arr_add_int(doc, entry, fact.actor);
		yyjson_mut_arr_add_int(doc, entry, fact.affected);
		yyjson_mut_arr_add_int(doc, entry, fact.point);
		yyjson_mut_arr_add_int(doc, entry, fact.team);
	}
}

void AddShots(yyjson_mut_doc *doc, yyjson_mut_val *track, const LogFile &replay) {
	std::vector<const ShotEntry *> shots;
	for (const ShotEntry &shot : replay.shots) {
		shots.push_back(&shot);
	}
	std::stable_sort(shots.begin(), shots.end(),
	                 [](const ShotEntry *a, const ShotEntry *b) { return a->broadcastTick < b->broadcastTick; });
	yyjson_mut_val *array = yyjson_mut_obj_add_arr(doc, track, "shots");
	for (const ShotEntry *shot : shots) {
		yyjson_mut_val *entry = yyjson_mut_arr_add_obj(doc, array);
		yyjson_mut_obj_add_int(doc, entry, "bt", shot->broadcastTick);
		yyjson_mut_obj_add_strcpy(doc, entry, "kind", shot->kind.c_str());
		yyjson_mut_obj_add_strcpy(doc, entry, "reason", shot->reason.c_str());
		yyjson_mut_obj_add_int(doc, entry, "target", shot->target);
		yyjson_mut_obj_add_int(doc, entry, "target2", shot->target2);
		yyjson_mut_obj_add_int(doc, entry, "rig", shot->rig);
		yyjson_mut_obj_add_int(doc, entry, "camera", shot->camera);
		yyjson_mut_val *position = yyjson_mut_obj_add_arr(doc, entry, "pos");
		for (double coordinate : shot->position) {
			yyjson_mut_arr_append(position, Tenths(doc, coordinate));
		}
		yyjson_mut_obj_add_val(doc, entry, "pitch", Tenths(doc, shot->angles[0]));
		yyjson_mut_obj_add_val(doc, entry, "yaw", Tenths(doc, shot->angles[1]));
		yyjson_mut_obj_add_val(doc, entry, "fov", Number(doc, shot->fov));
		yyjson_mut_obj_add_real(doc, entry, "duration", shot->duration);
		yyjson_mut_obj_add_real(doc, entry, "score", shot->score);
		yyjson_mut_obj_add_int(doc, entry, "event", shot->eventTick);
		yyjson_mut_obj_add_bool(doc, entry, "extend", shot->extend);
	}
}

// A measured value rounded to a whole number, -1 for none.
int WholeOrNone(double value) { return std::isnan(value) ? -1 : static_cast<int>(std::lround(value)); }

// The bits of a rig sample's "m" column.
constexpr int kMarkOnAir = 1;
constexpr int kMarkInSolid = 2;
constexpr int kMarkPathBlocked = 4;
constexpr int kMarkSubjectHidden = 8;
constexpr int kMarkTraced = 16;

int MarksOf(const RigSampleDetail &detail) {
	return (detail.onAir ? kMarkOnAir : 0) | (detail.inSolid ? kMarkInSolid : 0) |
	       (detail.pathBlocked ? kMarkPathBlocked : 0) | (detail.subjectHidden ? kMarkSubjectHidden : 0) |
	       (detail.traced ? kMarkTraced : 0);
}

// Every sample of every rig, with the speed and turn rate of the segment
// that ends at it and its marks.
void AddRigs(yyjson_mut_doc *doc, yyjson_mut_val *track, const RigMetricsInput &input, const RigMetrics &metrics) {
	yyjson_mut_val *rigs = yyjson_mut_obj_add_arr(doc, track, "rigs");
	for (const auto &[index, rows] : input.rigs) {
		const std::vector<RigSampleDetail> &details = metrics.details.at(index);
		yyjson_mut_val *rig = yyjson_mut_arr_add_obj(doc, rigs);
		yyjson_mut_obj_add_int(doc, rig, "rig", index);
		Columns columns(doc, rig, {"t", "ox", "oy", "oz", "lx", "ly", "lz", "usable", "jumped", "v", "w", "m"});
		for (size_t row = 0; row < rows.size(); row++) {
			const RigEntry &entry = rows[row];
			columns.AddInt(0, entry.tick);
			for (size_t axis = 0; axis < 3; axis++) {
				columns.Add(1 + axis, Tenths(doc, entry.origin[axis]));
				columns.Add(4 + axis, Tenths(doc, entry.look[axis]));
			}
			columns.AddInt(7, entry.usable ? 1 : 0);
			columns.AddInt(8, entry.jumped ? 1 : 0);
			columns.AddInt(9, WholeOrNone(details[row].speed));
			columns.AddInt(10, WholeOrNone(details[row].turnRate));
			columns.AddInt(11, MarksOf(details[row]));
		}
	}
}

void AddTrack(yyjson_mut_doc *doc, yyjson_mut_val *tracks, const LogFile &replay, const ViewInput &input) {
	const LogFile &timeline = *input.timeline;
	yyjson_mut_val *track = yyjson_mut_arr_add_obj(doc, tracks);
	yyjson_mut_obj_add_strcpy(doc, track, "name", BaseName(replay.path).c_str());
	AddShots(doc, track, replay);
	RigMetricsOptions rigOptions;
	rigOptions.limits = input.limits;
	rigOptions.world = input.world;
	RigMetricsInput rigInput = RigMetricsInputOf(replay, &timeline);
	RigMetrics rigMetrics = ComputeRigMetrics(rigInput, rigOptions);
	AddRigs(doc, track, rigInput, rigMetrics);
	std::string metrics = FormatMetrics(ComputeMetrics(MetricsInputOf({&replay, &timeline})));
	yyjson_mut_obj_add_strcpy(doc, track, "metrics", metrics.c_str());
	yyjson_mut_val *rigRows = yyjson_mut_obj_add_arr(doc, track, "rigRows");
	for (const RigMetricRow &row : RigMetricRows(rigMetrics)) {
		yyjson_mut_val *entry = yyjson_mut_arr_add_arr(doc, rigRows);
		yyjson_mut_arr_add_strcpy(doc, entry, row.label.c_str());
		yyjson_mut_arr_add_strcpy(doc, entry, row.onAir.c_str());
		yyjson_mut_arr_add_strcpy(doc, entry, row.all.c_str());
	}
}

// The first and last tick of anything the page shows.
std::pair<int, int> TickRangeOf(const ViewInput &input) {
	int first = INT_MAX, last = INT_MIN;
	auto take = [&first, &last](int tick) {
		first = std::min(first, tick);
		last = std::max(last, tick);
	};
	for (const SampleEntry &sample : input.timeline->samples) {
		take(sample.tick);
	}
	for (const LogFile *replay : {input.replay, input.compare}) {
		if (!replay) {
			continue;
		}
		for (const ShotEntry &shot : replay->shots) {
			take(shot.broadcastTick);
		}
	}
	return {first, last};
}

}  // namespace

std::string EscapedForScript(const std::string &json) {
	std::string escaped;
	escaped.reserve(json.size() + 64);
	for (char c : json) {
		if (c == '<') {
			escaped += "\\u003c";
		} else {
			escaped += c;
		}
	}
	return escaped;
}

SampleBounds SampleBoundsOf(const LogFile &timeline) {
	if (timeline.samples.empty()) {
		throw LabError(timeline.path + ": no samples");
	}
	SampleBounds bounds;
	const SampleEntry &first = timeline.samples.front();
	bounds.minX = bounds.maxX = first.origin[0];
	bounds.minY = bounds.maxY = first.origin[1];
	bounds.minZ = bounds.maxZ = first.origin[2];
	for (const SampleEntry &sample : timeline.samples) {
		bounds.minX = std::min(bounds.minX, sample.origin[0]);
		bounds.maxX = std::max(bounds.maxX, sample.origin[0]);
		bounds.minY = std::min(bounds.minY, sample.origin[1]);
		bounds.maxY = std::max(bounds.maxY, sample.origin[1]);
		bounds.minZ = std::min(bounds.minZ, sample.origin[2]);
		bounds.maxZ = std::max(bounds.maxZ, sample.origin[2]);
	}
	return bounds;
}

std::string ViewDataJson(const ViewInput &input) {
	const LogFile &timeline = *input.timeline;
	SampleBounds bounds = SampleBoundsOf(timeline);
	auto [firstTick, lastTick] = TickRangeOf(input);
	double interval = TickIntervalOf({input.replay, &timeline});

	JsonDocument document;
	yyjson_mut_doc *doc = document.Get();
	yyjson_mut_val *root = yyjson_mut_obj(doc);
	yyjson_mut_doc_set_root(doc, root);
	std::string map = timeline.recordings.empty() ? std::string() : timeline.recordings.back().map;
	yyjson_mut_obj_add_strcpy(doc, root, "map", map.c_str());
	yyjson_mut_obj_add_strcpy(doc, root, "timeline", BaseName(timeline.path).c_str());
	yyjson_mut_obj_add_real(doc, root, "interval", interval);
	yyjson_mut_obj_add_int(doc, root, "firstTick", firstTick);
	yyjson_mut_obj_add_int(doc, root, "lastTick", lastTick);
	yyjson_mut_val *limits = yyjson_mut_obj_add_obj(doc, root, "limits");
	yyjson_mut_obj_add_val(doc, limits, "speed", Number(doc, input.limits.speed));
	yyjson_mut_obj_add_val(doc, limits, "turn", Number(doc, input.limits.turn));
	yyjson_mut_obj_add_bool(doc, root, "traced", input.world != nullptr);
	yyjson_mut_val *boundsJson = yyjson_mut_obj_add_arr(doc, root, "bounds");
	for (double value : {bounds.minX, bounds.minY, bounds.maxX, bounds.maxY}) {
		yyjson_mut_arr_append(boundsJson, Number(doc, value));
	}
	if (input.backdrop) {
		const Backdrop &backdrop = *input.backdrop;
		yyjson_mut_val *backdropJson = yyjson_mut_obj_add_obj(doc, root, "backdrop");
		yyjson_mut_obj_add_strcpy(doc, backdropJson, "png", backdrop.pngDataUrl.c_str());
		yyjson_mut_obj_add_val(doc, backdropJson, "minX", Number(doc, backdrop.minX));
		yyjson_mut_obj_add_val(doc, backdropJson, "maxY", Number(doc, backdrop.maxY));
		yyjson_mut_obj_add_val(doc, backdropJson, "cell", Number(doc, backdrop.cell));
		yyjson_mut_obj_add_int(doc, backdropJson, "width", backdrop.width);
		yyjson_mut_obj_add_int(doc, backdropJson, "height", backdrop.height);
	} else {
		yyjson_mut_obj_add_null(doc, root, "backdrop");
	}
	AddPlayers(doc, root, timeline);
	AddFacts(doc, root, timeline);
	yyjson_mut_val *tracks = yyjson_mut_obj_add_arr(doc, root, "tracks");
	AddTrack(doc, tracks, *input.replay, input);
	if (input.compare) {
		AddTrack(doc, tracks, *input.compare, input);
	}
	return EscapedForScript(JsonText(doc, false));
}

}  // namespace lab
