// Copyright 2026 ETF2L Contributors, Dave
//
// Static props against the TF2 client's files; each test skips when its files
// are not installed.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "bsp_bytes.h"
#include "director/bsp/map.h"
#include "director/bsp/prop_model.h"
#include "director/bsp/static_props.h"
#include "director/bsp/vpk.h"
#include "lab/replay.h"
#include "test.h"

namespace {

using bsptest::Bytes;
using director::Mask;
using director::Trace;
using director::Vec3;
using director::bsp::LoadOptions;
using director::bsp::Map;

// The game directory's tf2_misc_dir.vpk, empty without a game directory.
std::string MiscArchivePath() {
	std::string gameDirectory = lab::DefaultGameDirectory();
	return gameDirectory.empty() ? "" : gameDirectory + "/tf2_misc_dir.vpk";
}

// cp_badlands.bsp where the tool finds maps, empty when it is not there.
std::string BadlandsPath() {
	director::bsp::Result<std::string> found =
	    director::bsp::FindMapFile("cp_badlands", lab::MapDirectories(lab::DefaultGameDirectory()));
	return found ? *found.value : "";
}

const std::string kBadlands = BadlandsPath();
const std::string kOilDrum = "models/props_2fort/oildrum.mdl";

std::unique_ptr<director::bsp::VpkArchive> OpenMiscArchive() {
	director::bsp::Result<director::bsp::VpkArchive> archive = director::bsp::VpkArchive::Open(MiscArchivePath());
	return std::move(archive.value);
}

// The map with or without props, its props' models from the game
// directory, or null when the map or the game's models are not installed; a
// map that is there but does not load fails the test.
std::unique_ptr<Map> LoadBadlands(bool staticProps) {
	if (kBadlands.empty() || !director::bsp::ReadFileBytes(kBadlands) || !OpenMiscArchive()) {
		return nullptr;
	}
	LoadOptions options;
	options.staticProps = staticProps;
	options.gameDirectory = lab::DefaultGameDirectory();
	director::bsp::Result<Map> map = Map::Load(kBadlands, options);
	if (!map) {
		test::Fail(__FILE__, __LINE__, map.error);
		throw test::Stop{};
	}
	return std::move(map.value);
}

bool SameTrace(const Trace &a, const Trace &b) {
	return a.hit == b.hit && a.fraction == b.fraction && a.end == b.end && a.normal == b.normal;
}

}  // namespace

TEST(PropsVpkListsAKnownModel) {
	std::unique_ptr<director::bsp::VpkArchive> archive = OpenMiscArchive();
	if (!archive) {
		SKIP("tf2_misc_dir.vpk is not installed");
	}
	CHECK(archive->FileCount() > 10000);
	CHECK(archive->Contains(kOilDrum));
	CHECK(!archive->Contains("models/props_2fort/no_such_model.mdl"));
	std::optional<std::vector<uint8_t>> model = archive->Read(kOilDrum);
	REQUIRE(model.has_value());
	REQUIRE(model->size() > 4);
	CHECK(std::string(model->begin(), model->begin() + 4) == "IDST");
}

TEST(PropsCollisionModelLiesInItsHull) {
	std::unique_ptr<director::bsp::VpkArchive> archive = OpenMiscArchive();
	if (!archive) {
		SKIP("tf2_misc_dir.vpk is not installed");
	}
	std::optional<std::vector<uint8_t>> mdl = archive->Read(kOilDrum);
	std::optional<std::vector<uint8_t>> phy = archive->Read("models/props_2fort/oildrum.phy");
	REQUIRE(mdl && phy);
	director::bsp::Result<director::bsp::ModelHull> hull = director::bsp::ParseModelHull(*mdl);
	director::bsp::Result<director::bsp::CollisionModel> collision = director::bsp::ParseCollisionModel(*phy);
	REQUIRE(hull);
	REQUIRE(collision);
	CHECK(!collision.value->pieces.empty());
	// A drum 32 units wide and 55 high, its collision a little inside the hull.
	for (int axis = 0; axis < 3; axis++) {
		CHECK_NEAR(collision.value->mins[axis], hull.value->mins[axis], 1.0);
		CHECK_NEAR(collision.value->maxs[axis], hull.value->maxs[axis], 1.0);
	}
	CHECK_NEAR(collision.value->maxs.z - collision.value->mins.z, 55.0, 1.0);
	CHECK_NEAR(collision.value->maxs.x - collision.value->mins.x, 32.0, 1.0);
}

// An oil drum of cp_badlands' static props stands at (49.6, 1745, 193.2).
TEST(PropsRayDownHitsABadlandsOilDrum) {
	std::unique_ptr<Map> withProps = LoadBadlands(true);
	if (!withProps) {
		SKIP("cp_badlands or the game's models are not installed");
	}
	std::unique_ptr<Map> withoutProps = LoadBadlands(false);
	director::bsp::PropStats stats = withProps->GetPropStats();
	CHECK(stats.total > 1000);
	CHECK(stats.collisionModel > 400);
	CHECK(stats.missingModel == 0);

	Vec3 drum{49.6f, 1745.0f, 193.2f};
	Vec3 start = drum + Vec3{0, 0, 120};
	Vec3 end = drum + Vec3{0, 0, 1};
	Trace hit = withProps->GetWorld().TraceRay(start, end, Mask::SolidBrushOnly);
	CHECK(hit.hit);
	CHECK_NEAR(hit.end.z, drum.z + 55.0f, 1.0);
	CHECK(hit.normal.z > 0.99f);
	Trace hull = withProps->GetWorld().TraceHull(start, end, {-8, -8, -8}, {8, 8, 8}, Mask::SolidBrushOnly);
	CHECK(hull.hit);
	CHECK_NEAR(hull.end.z, drum.z + 55.0f + 8.0f, 1.0);
	Trace miss = withoutProps->GetWorld().TraceRay(start, end, Mask::SolidBrushOnly);
	CHECK(!miss.hit || miss.end.z < drum.z + 2.0f);
}

TEST(PropsOffTracesAreTheWorldsAlone) {
	std::unique_ptr<Map> withoutProps = LoadBadlands(false);
	if (!withoutProps) {
		SKIP("cp_badlands or the game's models are not installed");
	}
	std::unique_ptr<Map> withProps = LoadBadlands(true);
	CHECK(withoutProps->GetWorld().Props() == nullptr);
	CHECK(withoutProps->GetPropStats().total == 0);
	director::bsp::Result<director::bsp::BspFile> file = director::bsp::BspFile::Read(kBadlands);
	REQUIRE(file);
	director::bsp::Result<director::bsp::BspWorld> bare = director::bsp::BspWorld::Build(*file.value);
	REQUIRE(bare);

	const auto &points = withoutProps->Info().points;
	uint32_t seed = 4711;
	auto nextAngle = [&seed]() {
		seed = seed * 1664525u + 1013904223u;
		return float(seed >> 8) / float(1u << 24) * 360.0f;
	};
	int same = 0, shortened = 0;
	const int count = 5000;
	for (int i = 0; i < count; i++) {
		Vec3 start = points[size_t(i) % points.size()].position + Vec3{0, 0, 64};
		Vec3 end = start + director::Forward(nextAngle() / 8.0f - 22.5f, nextAngle()) * 1500.0f;
		Trace off = withoutProps->GetWorld().TraceHull(start, end, {-8, -8, -8}, {8, 8, 8}, Mask::SolidBrushOnly);
		Trace on = withProps->GetWorld().TraceHull(start, end, {-8, -8, -8}, {8, 8, 8}, Mask::SolidBrushOnly);
		CHECK(SameTrace(off, bare.value->TraceHull(start, end, {-8, -8, -8}, {8, 8, 8}, Mask::SolidBrushOnly)));
		if (SameTrace(off, on)) {
			same++;
		} else if (on.fraction <= off.fraction) {
			shortened++;
		}
	}
	// Props only ever shorten a trace.
	CHECK(same + shortened == count);
	CHECK(shortened > 0);
}

TEST(PropsTraceCost) {
	std::unique_ptr<Map> withoutProps = LoadBadlands(false);
	if (!withoutProps) {
		SKIP("cp_badlands or the game's models are not installed");
	}
	auto begin = std::chrono::steady_clock::now();
	std::unique_ptr<Map> withProps = LoadBadlands(true);
	double loadSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
	director::bsp::PropStats stats = withProps->GetPropStats();
	std::printf("  cp_badlands: %d props, %d not solid, %d with a collision model, %d hull boxes, %d hull fallbacks, "
	            "%d without a .phy, %d missing; %zu pieces (%zu without volume), %zu planes; loaded in %.2f s\n",
	            stats.total, stats.notSolid, stats.collisionModel, stats.hullBox, stats.hullFallback,
	            stats.noCollisionModel, stats.missingModel, stats.pieces, stats.piecesWithoutVolume, stats.planes,
	            loadSeconds);

	const auto &points = withProps->Info().points;
	for (const Map *map : {withoutProps.get(), withProps.get()}) {
		uint32_t seed = 12345;
		auto nextAngle = [&seed]() {
			seed = seed * 1664525u + 1013904223u;
			return float(seed >> 8) / float(1u << 24) * 360.0f;
		};
		const int count = 100000;
		int hits = 0;
		auto start = std::chrono::steady_clock::now();
		for (int i = 0; i < count; i++) {
			Vec3 from = points[size_t(i) % points.size()].position + Vec3{0, 0, 64};
			Vec3 to = from + director::Forward(nextAngle() / 8.0f - 22.5f, nextAngle()) * 1000.0f;
			Trace trace = i % 2 == 0 ? map->GetWorld().TraceRay(from, to, Mask::Visible)
			                         : map->GetWorld().TraceHull(from, to, {-8, -8, -8}, {8, 8, 8}, Mask::SolidBrushOnly);
			hits += trace.hit ? 1 : 0;
		}
		double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
		std::printf("  %s: %d traces of 1000 units, half rays, half hulls: %.2f us each, %d hit\n",
		            map == withProps.get() ? "with props" : "without props", count, seconds * 1e6 / count, hits);
		CHECK(hits > 0);
	}
}

// A zero-size hull and a flat one: their faces bound no volume, so rays clip
// their bevels too and stop only where the props are. With the faces alone a
// ray beside the zero-size prop started solid, and one in the flat prop's
// plane beyond its edge as well.
TEST(PropsWithoutVolumeBlockOnlyWhereTheyAre) {
	Bytes zip = bsptest::StoredZip({{"models/point.mdl", bsptest::StudioModel({0, 0, 0}, {0, 0, 0})},
	                                {"models/plate.mdl", bsptest::StudioModel({-16, -16, 0}, {16, 16, 0})}});
	director::bsp::Result<director::bsp::PakFile> pak = director::bsp::PakFile::Parse(zip);
	REQUIRE(pak);
	director::bsp::GameFiles files("/nonexistent/tf", std::move(pak.value));
	std::vector<director::bsp::StaticProp> props(2);
	props[0].model = "models/point.mdl";
	props[0].solid = director::bsp::solid::kBbox;
	props[1].model = "models/plate.mdl";
	props[1].solid = director::bsp::solid::kBbox;
	props[1].origin = {0, 200, 0};
	director::bsp::PropCollision collision = director::bsp::PropCollision::Build(props, files);
	CHECK(collision.Stats().hullBox == 2);
	CHECK(collision.Stats().piecesWithoutVolume == 2);

	auto clip = [&](Vec3 start, Vec3 end, Vec3 extents) {
		director::bsp::PropRay ray{start, end - start, extents, extents == Vec3{}};
		director::bsp::detail::TraceResult trace;
		collision.Clip(ray, trace);
		return trace;
	};
	director::bsp::detail::TraceResult beside = clip({-100, 0.9f, 0}, {100, 0.9f, 0}, {});
	CHECK(beside.fraction == 1.0f);
	CHECK(!beside.startSolid);
	director::bsp::detail::TraceResult pastTheEdge = clip({-100, 216.5f, 0}, {100, 216.5f, 0}, {});
	CHECK(pastTheEdge.fraction == 1.0f);
	CHECK(!pastTheEdge.startSolid);
	// Edge on through the plate: it is entered at its edge.
	director::bsp::detail::TraceResult edgeOn = clip({-100, 200, 0}, {100, 200, 0}, {});
	CHECK(!edgeOn.startSolid);
	CHECK_NEAR(edgeOn.fraction, 84.0 / 200.0, 0.001);
	CHECK((edgeOn.planeNormal == Vec3{-1, 0, 0}));
	// Boxes still land on it.
	director::bsp::detail::TraceResult box = clip({0, 200, 50}, {0, 200, -50}, {8, 8, 8});
	CHECK_NEAR(box.fraction, (50.0 - 8.0) / 100.0, 0.001);
	CHECK((box.planeNormal == Vec3{0, 0, 1}));
}
