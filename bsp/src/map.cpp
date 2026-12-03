// Copyright 2026 ETF2L Contributors, Dave
#include "director/bsp/map.h"

#include <algorithm>
#include <exception>
#include <filesystem>
#include <fstream>

#include "director/bsp/game_files.h"
#include "director/bsp/static_props.h"

namespace director::bsp {

namespace {

// The file name without its directories and extension.
std::string MapNameOf(const std::string &path) {
	size_t slash = path.find_last_of("/\\");
	std::string file = slash == std::string::npos ? path : path.substr(slash + 1);
	size_t dot = file.rfind('.');
	return dot == std::string::npos ? file : file.substr(0, dot);
}

// A name that stays in the directory it is looked up in: not empty, no path
// separator or NUL, and not "." or "..". A map's name may come from a demo.
bool IsPlainFileName(const std::string &name) {
	bool hasSeparatorOrNul = name.find_first_of(std::string("/\\\0", 3)) != std::string::npos;
	return !hasSeparatorOrNul && !name.empty() && name != "." && name != "..";
}

bool IsEnabled(const Entity &entity) { return entity.GetInt("StartDisabled").value_or(0) == 0; }

// CTeamControlPointMaster::FindControlPoints: the active points (StartDisabled
// 0), the first of each point_index in lump order, numbered from 0 in the
// order of their point_index.
std::vector<ControlPoint> ReadControlPoints(const std::vector<Entity> &entities) {
	struct Found {
		int pointIndex;
		ControlPoint point;
	};
	std::vector<Found> found;
	for (const Entity &entity : entities) {
		if (!entity.IsClass("team_control_point") || !IsEnabled(entity)) {
			continue;
		}
		int pointIndex = entity.GetInt("point_index").value_or(0);
		bool isDuplicate = std::any_of(found.begin(), found.end(), [&](const Found &f) { return f.pointIndex == pointIndex; });
		if (isDuplicate) {
			continue;
		}
		ControlPoint point;
		point.position = entity.GetVector("origin").value_or(Vec3{});
		point.name = entity.Get("targetname").value_or("");
		found.push_back({pointIndex, point});
	}
	std::stable_sort(found.begin(), found.end(), [](const Found &a, const Found &b) { return a.pointIndex < b.pointIndex; });
	std::vector<ControlPoint> points;
	for (Found &f : found) {
		f.point.index = int(points.size());
		points.push_back(f.point);
	}
	return points;
}

int PointNamed(const std::vector<ControlPoint> &points, const std::string &targetName) {
	for (const ControlPoint &point : points) {
		if (EqualsIgnoreCase(point.name, targetName)) {
			return point.index;
		}
	}
	return kNoPoint;
}

MapCamera ReadCamera(const std::vector<ControlPoint> &points, const Entity &entity, int index) {
	MapCamera camera;
	camera.entity = index;
	camera.origin = entity.GetVector("origin").value_or(Vec3{});
	camera.angles = entity.GetVector("angles").value_or(Vec3{});
	float fov = entity.GetFloat("fov").value_or(0.0f);
	camera.fov = fov == 0.0f ? 90.0f : fov;
	camera.welcome = entity.GetInt("defaultwelcome").value_or(0) != 0;
	std::string team = entity.Get("associated_team_entity").value_or("");
	camera.point = team.empty() ? kNoPoint : PointNamed(points, team);
	return camera;
}

// The options' game directory, or the one above the map file's directory,
// taken lexically: "." for a map in "maps/", ".." for one in the working
// directory. GameFiles finds hl2/ next to it.
std::string GameDirectoryOf(const std::string &mapPath, const LoadOptions &options) {
	if (!options.gameDirectory.empty()) {
		return options.gameDirectory;
	}
	std::filesystem::path mapDirectory = std::filesystem::path(mapPath).parent_path();
	if (mapDirectory.empty()) {
		mapDirectory = ".";
	}
	std::filesystem::path gameDirectory = (mapDirectory / "..").lexically_normal();
	// "tf/maps/.." is "tf/": without the separator, as a directory is named.
	if (gameDirectory.has_relative_path() && !gameDirectory.has_filename()) {
		gameDirectory = gameDirectory.parent_path();
	}
	return gameDirectory.string();
}

Result<PropCollision> LoadProps(BspFile &file, const std::string &gameDirectory) {
	Result<std::vector<StaticProp>> props = ParseStaticProps(file.staticProps);
	if (!props) {
		return {nullptr, props.error};
	}
	Result<PakFile> pakFile = PakFile::Parse(std::move(file.pakfile));
	if (!pakFile) {
		return {nullptr, pakFile.error};
	}
	GameFiles files(gameDirectory, std::move(pakFile.value));
	return {std::make_unique<PropCollision>(PropCollision::Build(*props.value, files)), ""};
}

}  // namespace

MapInfo ReadMapInfo(const std::vector<Entity> &entities, const std::string &name) {
	MapInfo info;
	info.name = name;
	info.points = ReadControlPoints(entities);
	for (size_t i = 0; i < entities.size(); i++) {
		const Entity &entity = entities[i];
		if (entity.IsClass("info_observer_point") && IsEnabled(entity)) {
			info.cameras.push_back(ReadCamera(info.points, entity, int(i)));
		}
	}
	return info;
}

Result<Map> Map::Load(const std::string &path, const LoadOptions &options) {
	try {
		return Assemble(path, options);
	} catch (const std::exception &error) {
		return {nullptr, path + ": cannot load the map: " + error.what()};
	}
}

Result<Map> Map::Assemble(const std::string &path, const LoadOptions &options) {
	Result<BspFile> file = BspFile::Read(path);
	if (!file) {
		return {nullptr, file.error};
	}
	Result<std::vector<Entity>> entities = ParseEntities(file.value->entities);
	if (!entities) {
		return {nullptr, path + ": entity lump: " + entities.error};
	}
	std::unique_ptr<PropCollision> props;
	if (options.staticProps) {
		Result<PropCollision> loaded = LoadProps(*file.value, GameDirectoryOf(path, options));
		if (!loaded) {
			return {nullptr, path + ": " + loaded.error};
		}
		props = std::move(loaded.value);
	}
	Result<BspWorld> world = BspWorld::Build(*file.value, std::move(props));
	if (!world) {
		return {nullptr, path + ": " + world.error};
	}
	std::unique_ptr<Map> map(new Map());
	map->world_ = std::move(world.value);
	map->info_ = ReadMapInfo(*entities.value, MapNameOf(path));
	return {std::move(map), ""};
}

Result<std::string> FindMapFile(const std::string &name, const std::vector<std::string> &directories) {
	if (!IsPlainFileName(name)) {
		return {nullptr, "the map name \"" + name + "\" is no plain file name"};
	}
	for (const std::string &directory : directories) {
		std::string path = directory;
		if (!path.empty() && path.back() != '/' && path.back() != '\\') {
			path += '/';
		}
		path += name + ".bsp";
		if (std::ifstream(path, std::ios::binary)) {
			return {std::make_unique<std::string>(path), ""};
		}
	}
	std::string searched;
	for (const std::string &directory : directories) {
		searched += (searched.empty() ? "" : ", ") + directory;
	}
	return {nullptr, "map " + name + " is in none of the map directories (" + searched + ")"};
}

}  // namespace director::bsp
