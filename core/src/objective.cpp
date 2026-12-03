// Copyright 2026 ETF2L Contributors, Dave
#include "director/objective.h"

#include <stdexcept>

#include "director/snapshots.h"
#include "tick_order.h"

namespace director {

namespace {

bool IsPointOrNone(int point) {
	return point == kNoPoint || (point >= 0 && point < kMaxControlPoints);
}

bool IsTeamOrNone(int team) {
	return team >= kTeamUnassigned && team <= kTeamBlue;
}

constexpr int kNotOfAPoint = -1;

// Takes value when check passes, else maps it to replacement and notes the
// problem (the first one only): what the value is, of point unless that is
// kNotOfAPoint, and the range it should be in.
template <typename Check>
void ParseValue(int &value, Check check, int replacement, const char *what, int point, const char *range,
                ParsedObjectiveSample &parsed) {
	if (check(value)) {
		return;
	}
	if (parsed.problem.empty()) {
		std::string name = point == kNotOfAPoint ? what : std::string(what) + " of point " + std::to_string(point);
		parsed.problem = name + " " + std::to_string(value) + " is not " + range;
	}
	value = replacement;
	parsed.mapped++;
}

}  // namespace

ParsedObjectiveSample ParseObjectiveSample(const ObjectiveSample &raw) {
	ParsedObjectiveSample parsed;
	parsed.sample = raw;
	ObjectiveSample &sample = parsed.sample;
	ParseValue(sample.contestedPoint, IsPointOrNone, kNoPoint, "contested point", kNotOfAPoint, "-1 to 7", parsed);
	ParseValue(sample.frontlinePoint, IsPointOrNone, kNoPoint, "frontline point", kNotOfAPoint, "-1 to 7", parsed);
	for (int point = 0; point < kMaxControlPoints; point++) {
		ParseValue(sample.owners[point], IsTeamOrNone, kTeamUnassigned, "owner", point, "0 to 3", parsed);
		ParseValue(sample.cappingTeams[point], IsTeamOrNone, kTeamUnassigned, "capping team", point, "0 to 3", parsed);
	}
	return parsed;
}

Objective::Objective(const MapInfo &map) {
	SetPoints(map);
}

void Objective::SetPoints(const MapInfo &map) {
	points_.clear();
	points_.reserve(map.points.size());
	for (const ControlPoint &point : map.points) {
		if (point.index != static_cast<int>(points_.size())) {
			throw std::logic_error("MapInfo's control points must be one per index from 0, not " +
			                       std::to_string(point.index) + " at " + std::to_string(points_.size()));
		}
		points_.push_back(point.position);
	}
}

void Objective::AddSample(const ObjectiveSample &sample) {
	ParsedObjectiveSample parsed = ParseObjectiveSample(sample);
	if (!parsed.problem.empty()) {
		throw std::invalid_argument("objective sample at tick " + std::to_string(sample.tick) + ": " + parsed.problem);
	}
	detail::InsertInTickOrder(samples_, sample);
}

void Objective::Prune(int tick) {
	int keepFrom = detail::FirstIndexAtOrAfter(samples_, tick) - 1;
	if (keepFrom <= 0) {
		return;
	}
	samples_.erase(samples_.begin(), samples_.begin() + keepFrom);
}

bool Objective::GetAt(int tick, ObjectiveSample &sample) const {
	int index = detail::FirstIndexAtOrAfter(samples_, tick + 1) - 1;
	if (index < 0) {
		return false;
	}
	sample = samples_[static_cast<size_t>(index)];
	return true;
}

bool Objective::PointAt(int index, int tick, ControlPointState &point) const {
	if (index < 0 || index >= PointCount()) {
		return false;
	}

	point = ControlPointState{};
	point.index = index;
	point.position = points_[static_cast<size_t>(index)];

	ObjectiveSample sample;
	if (index < kMaxControlPoints && GetAt(tick, sample)) {
		point.owner = sample.owners[index];
		point.cappingTeam = sample.cappingTeams[index];
	}
	return true;
}

int Objective::ContestedPointAt(int tick) const {
	ObjectiveSample sample;
	return GetAt(tick, sample) ? sample.contestedPoint : kNoPoint;
}

int Objective::FrontlinePointAt(int tick) const {
	ObjectiveSample sample;
	return GetAt(tick, sample) ? sample.frontlinePoint : kNoPoint;
}

bool Objective::IsRoundActiveAt(int tick) const {
	ObjectiveSample sample;
	return GetAt(tick, sample) && sample.roundActive;
}

}  // namespace director
