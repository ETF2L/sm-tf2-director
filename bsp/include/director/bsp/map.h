// Copyright 2026 ETF2L Contributors, Dave
//
// A map loaded from its BSP file: the world to trace against and what the
// director knows of the map (director::MapInfo) from the entity lump.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "director/bsp/bsp_file.h"
#include "director/bsp/bsp_world.h"
#include "director/bsp/entities.h"
#include "director/map.h"

namespace director::bsp {

// MapInfo from the entity lump:
// - points: the team_control_point entities as the game's control point
//   master takes them (CTeamControlPointMaster::FindControlPoints): those
//   with StartDisabled 0 or none, the first of each point_index in lump
//   order, numbered from 0 in the order of their point_index, which is the
//   m_iPointIndex they have in game (cp_badlands keys its points 1 to 5).
// - cameras: the info_observer_point entities with StartDisabled 0 or none,
//   in lump order, `entity` their index in the lump; fov 90 where the map
//   gives none or 0; `point` the index of the point whose targetname is the
//   associated_team_entity (case ignored), kNoPoint for none or an unknown
//   name.
MapInfo ReadMapInfo(const std::vector<Entity> &entities, const std::string &name);

struct LoadOptions {
	// Whether traces hit the map's static props (prop_collision.h).
	bool staticProps = true;
	// The tf directory of the TF2 installation the props' models are read
	// from (with hl2 next to it); empty: the directory above the map file's
	// directory, as for a map in tf/maps/.
	std::string gameDirectory;
};

class Map {
public:
	// Reads the BSP file at the path; the map is named after the file.
	static Result<Map> Load(const std::string &path, const LoadOptions &options = {});

	const BspWorld &GetWorld() const { return *world_; }
	const MapInfo &Info() const { return info_; }
	// What became of the static props; all zero when they were not loaded.
	PropStats GetPropStats() const { return world_->Props() ? world_->Props()->Stats() : PropStats{}; }

private:
	Map() = default;
	// Load without catching what the allocations throw.
	static Result<Map> Assemble(const std::string &path, const LoadOptions &options);

	std::unique_ptr<BspWorld> world_;
	MapInfo info_;
};

// The first directory holding `<name>.bsp`, as that file's path. An error
// for a name that could lead out of the directories (empty, with a path
// separator or NUL, or "." or "..") or that none of them holds.
Result<std::string> FindMapFile(const std::string &name, const std::vector<std::string> &directories);

}  // namespace director::bsp
