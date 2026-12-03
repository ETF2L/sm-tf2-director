// Copyright 2026 ETF2L Contributors, Dave
//
// What the director knows of a map that does not change while it runs: its
// observer cameras and where its control points stand. On a game server it
// comes from the map's entities, in the lab from the BSP's entity lump.
#pragma once

#include <string>
#include <vector>

#include "director/math.h"

namespace director {

constexpr int kNoPoint = -1;  // NO_POINT

// An enabled info_observer_point.
struct MapCamera {
	int entity = 0;  // its entity index live, its order in the entity lump offline
	Vec3 origin;
	Vec3 angles;
	float fov = 90.0f;      // 90 where the map gives none
	int point = kNoPoint;   // control point index of its associated team entity
	bool welcome = false;   // the map's default welcome camera
};

// A control point's index (m_iPointIndex, its place in the objective
// resource) and position.
struct ControlPoint {
	int index = 0;
	Vec3 position;
	std::string name;
};

struct MapInfo {
	std::string name;
	std::vector<MapCamera> cameras;
	std::vector<ControlPoint> points;  // sorted by index, one per index from 0
};

}  // namespace director
