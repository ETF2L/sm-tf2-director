// Copyright 2026 ETF2L Contributors, Dave
//
// A top-down height map of a map's world: for every cell of a grid, the
// height of the walkable floor a ray straight down from above finds first.
#pragma once

#include <cstdint>
#include <vector>

#include "director/world.h"

namespace lab {

// The part of the map to trace, in world units.
struct HeightMapArea {
	double minX = 0.0;
	double minY = 0.0;
	double maxX = 0.0;
	double maxY = 0.0;
	double topZ = 0.0;     // where the rays start
	double bottomZ = 0.0;  // where they give up
	double cell = 16.0;    // the grid's spacing
};

struct HeightMap {
	int width = 0;   // cells along x, from minX
	int height = 0;  // cells along y, row 0 at maxY (north up)
	double minX = 0.0;
	double maxY = 0.0;
	double cell = 16.0;
	std::vector<float> floors;  // per cell, row major; NaN where nothing walkable was found
	float lowest = 0.0f;
	float highest = 0.0f;

	bool HasFloor(int x, int y) const;
	float FloorAt(int x, int y) const { return floors[static_cast<size_t>(y) * width + x]; }
};

// Traces every cell's center. A start point outside the world or in solid
// moves down by 64 units until one is free; a hit steeper than a walkable
// slope (normal z under 0.7) goes on below it.
HeightMap TraceHeightMap(const director::World &world, const HeightMapArea &area);

// Gray and alpha pixels (two bytes each) of the map: lighter is higher,
// darker outlines at steps over 24 units, a faint hatch where there is no
// floor, transparent between its lines.
std::vector<uint8_t> ShadeHeightMap(const HeightMap &map);

}  // namespace lab
