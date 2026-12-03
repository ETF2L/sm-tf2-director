// Copyright 2026 ETF2L Contributors, Dave
#include "lab/height_map.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "lab/error.h"

namespace lab {

namespace {

constexpr float kWalkableNormalZ = 0.7f;
constexpr float kStartStep = 64.0f;
constexpr float kBelowSteepHit = 4.0f;
constexpr int kMaxAttempts = 256;
constexpr float kStepOutline = 24.0f;

// The floor below (x, y) from topZ down, NaN without one.
float FloorBelow(const director::World &world, float x, float y, float topZ, float bottomZ) {
	float startZ = topZ;
	for (int attempt = 0; attempt < kMaxAttempts && startZ > bottomZ; attempt++) {
		director::Vec3 start{x, y, startZ};
		if (world.PointOutsideWorld(start)) {
			startZ -= kStartStep;
			continue;
		}
		director::Trace trace = world.TraceRay(start, {x, y, bottomZ}, director::Mask::SolidBrushOnly);
		if (!trace.hit) {
			return std::numeric_limits<float>::quiet_NaN();
		}
		if (trace.fraction <= 0.0f) {
			startZ -= kStartStep;
			continue;
		}
		if (trace.normal.z >= kWalkableNormalZ) {
			return trace.end.z;
		}
		startZ = trace.end.z - kBelowSteepHit;
	}
	return std::numeric_limits<float>::quiet_NaN();
}

uint8_t ToByte(double value) { return static_cast<uint8_t>(std::clamp(value, 0.0, 255.0)); }

}  // namespace

bool HeightMap::HasFloor(int x, int y) const {
	return x >= 0 && y >= 0 && x < width && y < height && !std::isnan(FloorAt(x, y));
}

HeightMap TraceHeightMap(const director::World &world, const HeightMapArea &area) {
	if (area.cell <= 0.0 || area.maxX <= area.minX || area.maxY <= area.minY || area.topZ <= area.bottomZ) {
		throw LabError("height map: empty area");
	}
	HeightMap map;
	map.cell = area.cell;
	map.minX = area.minX;
	map.maxY = area.maxY;
	map.width = static_cast<int>(std::ceil((area.maxX - area.minX) / area.cell));
	map.height = static_cast<int>(std::ceil((area.maxY - area.minY) / area.cell));
	map.floors.assign(static_cast<size_t>(map.width) * map.height, std::numeric_limits<float>::quiet_NaN());
	map.lowest = std::numeric_limits<float>::max();
	map.highest = std::numeric_limits<float>::lowest();
	for (int row = 0; row < map.height; row++) {
		float y = static_cast<float>(area.maxY - (row + 0.5) * area.cell);
		for (int column = 0; column < map.width; column++) {
			float x = static_cast<float>(area.minX + (column + 0.5) * area.cell);
			float floor = FloorBelow(world, x, y, static_cast<float>(area.topZ), static_cast<float>(area.bottomZ));
			map.floors[static_cast<size_t>(row) * map.width + column] = floor;
			if (!std::isnan(floor)) {
				map.lowest = std::min(map.lowest, floor);
				map.highest = std::max(map.highest, floor);
			}
		}
	}
	if (map.lowest > map.highest) {
		map.lowest = map.highest = 0.0f;
	}
	return map;
}

std::vector<uint8_t> ShadeHeightMap(const HeightMap &map) {
	std::vector<uint8_t> pixels(static_cast<size_t>(map.width) * map.height * 2, 0);
	const double range = std::max(1.0f, map.highest - map.lowest);
	const int neighbors[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
	for (int y = 0; y < map.height; y++) {
		for (int x = 0; x < map.width; x++) {
			uint8_t *pixel = &pixels[(static_cast<size_t>(y) * map.width + x) * 2];
			if (!map.HasFloor(x, y)) {
				bool isHatchLine = (x + y) % 6 == 0;
				pixel[0] = 110;
				pixel[1] = isHatchLine ? 120 : 0;
				continue;
			}
			float floor = map.FloorAt(x, y);
			bool isStep = false;
			for (const auto &offset : neighbors) {
				int nx = x + offset[0], ny = y + offset[1];
				isStep = isStep || !map.HasFloor(nx, ny) || std::fabs(map.FloorAt(nx, ny) - floor) > kStepOutline;
			}
			double shade = 70.0 + 150.0 * (floor - map.lowest) / range;
			pixel[0] = ToByte(isStep ? shade * 0.55 : shade);
			pixel[1] = 255;
		}
	}
	return pixels;
}

}  // namespace lab
