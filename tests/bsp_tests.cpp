// Copyright 2026 ETF2L Contributors, Dave
//
// The BSP world against the maps of DIRECTOR_MAPS, else the TF2 client's (as
// the tool finds them, lab/replay.h); each test skips when its maps are not
// installed.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "director/bsp/map.h"
#include "lab/replay.h"
#include "test.h"

namespace {

using director::Mask;
using director::Trace;
using director::Vec3;
using director::bsp::Map;

const std::vector<std::string> kMaps = {
	"cp_process_f12",        "cp_sunshine",     "cp_snakewater_final1", "koth_bagel_rc13", "cp_metalworks_f7",
	"cp_granary_pro_rc17a3", "cp_gullywash_f9", "koth_product_final",   "cp_badlands",
};

const Vec3 kEyeHeight{0.0f, 0.0f, 64.0f};

// The loaded map, or null when it is not installed; a map that is there but
// does not load fails the test.
std::unique_ptr<Map> LoadMap(const std::string &name) {
	director::bsp::Result<std::string> path =
	    director::bsp::FindMapFile(name, lab::MapDirectories(lab::DefaultGameDirectory()));
	if (!path) {
		return nullptr;
	}
	director::bsp::Result<Map> map = Map::Load(*path.value);
	if (!map) {
		test::Fail(__FILE__, __LINE__, name + ": " + map.error);
		throw test::Stop{};
	}
	return std::move(map.value);
}

}  // namespace

TEST(BspLoadsEveryMap) {
	int loaded = 0;
	for (const std::string &name : kMaps) {
		std::unique_ptr<Map> map = LoadMap(name);
		if (!map) {
			continue;
		}
		loaded++;
		CHECK(map->Info().name == name);
		CHECK(!map->Info().points.empty());
		CHECK(map->GetWorld().BrushCount() > 0);
	}
	if (loaded == 0) {
		SKIP("no maps installed");
	}
}

TEST(BspBadlandsHasFivePointsAndCameras) {
	std::unique_ptr<Map> map = LoadMap("cp_badlands");
	if (!map) {
		SKIP("cp_badlands is not installed");
	}
	const std::vector<Vec3> expected = {
		{-768, -4096, -4}, {-1844, -1656, 404}, {0, 0, 292}, {1848, 1656, 404}, {768, 4096, -4}};
	const auto &points = map->Info().points;
	REQUIRE(points.size() == expected.size());
	for (size_t i = 0; i < points.size(); i++) {
		CHECK(points[i].index == int(i));
		CHECK(director::Distance(points[i].position, expected[i]) < 16.0f);
	}
	CHECK(!map->Info().cameras.empty());
}

TEST(BspKothMapsHaveOnePoint) {
	int loaded = 0;
	for (const char *name : {"koth_bagel_rc13", "koth_product_final"}) {
		std::unique_ptr<Map> map = LoadMap(name);
		if (!map) {
			continue;
		}
		loaded++;
		REQUIRE(map->Info().points.size() == 1);
		CHECK(map->Info().points[0].index == 0);
	}
	if (loaded == 0) {
		SKIP("no koth map installed");
	}
}

// Points whose floor is not part of the world model: cp_badlands' last points
// stand on a static prop (props_badlands/waste_elevator_reference.mdl),
// koth_bagel's point on func_door platforms.
bool StandsOnTheWorld(const std::string &map, const std::string &point) {
	bool isOnProp = map == "cp_badlands" && (point == "cap_blue_1" || point == "cap_red_1");
	bool isOnBrushEntity = map == "koth_bagel_rc13" && point == "cp_koth";
	return !isOnProp && !isOnBrushEntity;
}

TEST(BspRayDownFromAbovePointsHitsTheFloor) {
	int loaded = 0;
	for (const std::string &name : kMaps) {
		std::unique_ptr<Map> map = LoadMap(name);
		if (!map) {
			continue;
		}
		loaded++;
		for (const auto &point : map->Info().points) {
			if (!StandsOnTheWorld(name, point.name)) {
				continue;
			}
			Vec3 start = point.position + kEyeHeight;
			Trace trace = map->GetWorld().TraceRay(start, point.position - kEyeHeight, Mask::SolidBrushOnly);
			CHECK(trace.hit);
			CHECK(trace.normal.z > 0.7f);
			// A point's origin is its base model's, up to 10 units above the floor.
			CHECK_NEAR(trace.end.z, point.position.z, 12.0);
			CHECK_NEAR(trace.end.z, start.z - 128.0f * trace.fraction, 0.01);
		}
	}
	if (loaded == 0) {
		SKIP("no maps installed");
	}
}

TEST(BspHullTraceThroughTheMapStopsEarly) {
	std::unique_ptr<Map> map = LoadMap("cp_badlands");
	if (!map) {
		SKIP("cp_badlands is not installed");
	}
	const auto &points = map->Info().points;
	Vec3 start = points.front().position + kEyeHeight;
	Vec3 end = points.back().position + kEyeHeight;
	Trace trace = map->GetWorld().TraceHull(start, end, {-8, -8, -8}, {8, 8, 8}, Mask::SolidBrushOnly);
	CHECK(trace.hit);
	CHECK(trace.fraction < 0.5f);
	CHECK(director::Distance(trace.end, start) < director::Distance(end, start) * 0.5f);
}

TEST(BspRayInOpenAirDoesNotHit) {
	std::unique_ptr<Map> map = LoadMap("cp_badlands");
	if (!map) {
		SKIP("cp_badlands is not installed");
	}
	for (const auto &point : map->Info().points) {
		Vec3 start = point.position + kEyeHeight;
		Vec3 end = start + Vec3{0, 0, 50};
		Trace trace = map->GetWorld().TraceRay(start, end, Mask::Visible);
		CHECK(!trace.hit);
		CHECK(trace.fraction == 1.0f);
		CHECK(trace.end == end);
	}
}

TEST(BspPointOutsideWorld) {
	std::unique_ptr<Map> map = LoadMap("cp_badlands");
	if (!map) {
		SKIP("cp_badlands is not installed");
	}
	CHECK(map->GetWorld().PointOutsideWorld({20000, 20000, 20000}));
	for (const auto &point : map->Info().points) {
		CHECK(!map->GetWorld().PointOutsideWorld(point.position + kEyeHeight));
	}
}

TEST(BspHullTraceTiming) {
	std::unique_ptr<Map> map = LoadMap("cp_process_f12");
	if (!map) {
		SKIP("cp_process_f12 is not installed");
	}
	const auto &points = map->Info().points;
	REQUIRE(!points.empty());
	const int count = 100000;
	uint32_t seed = 12345;
	auto nextAngle = [&seed]() {
		seed = seed * 1664525u + 1013904223u;
		return float(seed >> 8) / float(1u << 24) * 360.0f;
	};
	int hits = 0;
	auto begin = std::chrono::steady_clock::now();
	for (int i = 0; i < count; i++) {
		Vec3 start = points[size_t(i) % points.size()].position + kEyeHeight;
		Vec3 end = start + director::Forward(nextAngle() / 8.0f - 22.5f, nextAngle()) * 500.0f;
		Trace trace = map->GetWorld().TraceHull(start, end, {-8, -8, -8}, {8, 8, 8}, Mask::SolidBrushOnly);
		hits += trace.hit ? 1 : 0;
	}
	double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
	std::printf("  %d hull traces of 500 units on cp_process_f12: %.3f s (%.2f us each), %d hit\n", count, seconds,
	            seconds * 1e6 / count, hits);
	CHECK(hits > 0);
	CHECK(hits < count);
}
