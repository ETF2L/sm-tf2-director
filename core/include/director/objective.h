// Copyright 2026 ETF2L Contributors, Dave
//
// Objective state for control point modes (objective.inc): the tick-stamped
// objective samples and the state of a control point at a tick. Point indices
// follow the map's point_index keyvalue, which runs spatially from one team's
// last point to the other's.
//
// The plugin's Objective_GetPoint, Objective_PointCount,
// Objective_ContestedPoint, Objective_FrontlinePoint and
// Objective_IsRoundActive read the live server's tf_objective_resource, also
// during a replay, which mixes the live game into a replayed match. Here a
// point's state at a tick comes from the map (count and positions by index)
// and from the objective sample at or before that tick, and nothing else:
//
// - index, position: MapInfo's point of that index.
// - owner, cappingTeam: the sample's owners and cappingTeams; 0 for a point
//   past MAX_CONTROL_POINTS or without any sample at or before the tick.
// - teamInZone 0, capProgress 0, locked false, playersOnPoint all 0: the
//   sample does not record them, and nothing recorded tells them exactly. A
//   capping team is not always in the zone (a capture decays after its
//   cappers leave), locked depends on the map's logic and round state, and
//   playersOnPoint counts the capture area's touchers, not players near the
//   position. None of the director's decisions reads them; the contested
//   point and the frontline, the only results of the plugin built on them,
//   are recorded in the sample as they were live.
// - contested point, frontline point, round active: as the sample recorded
//   them, kNoPoint, kNoPoint and false without a sample.
#pragma once

#include <string>
#include <vector>

#include "director/map.h"
#include "director/math.h"

namespace director {

constexpr int kMaxControlPoints = 8;      // MAX_CONTROL_POINTS
constexpr int kMaxControlPointTeams = 4;  // MAX_CONTROL_POINT_TEAMS

struct ControlPointState {
	int index = 0;
	Vec3 position;
	int owner = 0;         // team number, 0 for neutral
	int cappingTeam = 0;   // team currently capturing, 0 for none
	int teamInZone = 0;    // never known offline, see above
	float capProgress = 0.0f;
	bool locked = false;
	int playersOnPoint[kMaxControlPointTeams] = {0, 0, 0, 0};
};

// The objective state at one tick, enough for the director's decisions.
struct ObjectiveSample {
	int tick = 0;
	int contestedPoint = 0;
	int frontlinePoint = 0;
	bool roundActive = false;
	int owners[kMaxControlPoints] = {0, 0, 0, 0, 0, 0, 0, 0};
	int cappingTeams[kMaxControlPoints] = {0, 0, 0, 0, 0, 0, 0, 0};
};

// A sample as it came from outside (a log line, the plugin), parsed into
// what the store holds: the contested and frontline point kNoPoint or 0 to
// kMaxControlPoints - 1, every owner and capping team a team number 0 to
// kTeamBlue (3).
struct ParsedObjectiveSample {
	// The sample with every value out of range mapped: a point to kNoPoint,
	// a team to 0. The recorded matches hold only values in range.
	ObjectiveSample sample;
	// The first value out of range, as "contested point 9 is not -1 to 7";
	// empty when the sample was in range.
	std::string problem;
	// How many values were mapped.
	int mapped = 0;
};
ParsedObjectiveSample ParseObjectiveSample(const ObjectiveSample &raw);

class Objective {
public:
	// The control points of the map, one per index from 0; throws
	// std::logic_error for points that are not.
	explicit Objective(const MapInfo &map);

	// Takes the map's control points anew; the samples stay. Throws
	// std::logic_error for points that are not one per index from 0.
	void SetPoints(const MapInfo &map);

	// Forgets the samples; the map's points stay.
	void Clear() { samples_.clear(); }
	// Adds a sample taken elsewhere, for example read back from a log, in
	// tick order: appended, or an older one inserted after the samples of its
	// tick and older ones. Only parsed samples enter the store: a sample that
	// ParseObjectiveSample finds a problem in throws std::invalid_argument.
	void AddSample(const ObjectiveSample &sample);
	// Drops samples older than tick, keeping the newest one before it.
	void Prune(int tick);
	// The newest objective sample at or before tick. Returns false if there is none.
	bool GetAt(int tick, ObjectiveSample &sample) const;
	int SampleCount() const { return static_cast<int>(samples_.size()); }

	// Number of control points on the map, 0 when the map has none.
	int PointCount() const { return static_cast<int>(points_.size()); }
	// The state of the point at index at tick, see above. Returns false for an
	// index outside 0 to PointCount() - 1.
	bool PointAt(int index, int tick, ControlPointState &point) const;
	// The recorded Objective_ContestedPoint, Objective_FrontlinePoint and
	// Objective_IsRoundActive of the sample at or before tick.
	int ContestedPointAt(int tick) const;
	int FrontlinePointAt(int tick) const;
	bool IsRoundActiveAt(int tick) const;

private:
	std::vector<Vec3> points_;
	std::vector<ObjectiveSample> samples_;
};

}  // namespace director
