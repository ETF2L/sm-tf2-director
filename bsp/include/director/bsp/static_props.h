// Copyright 2026 ETF2L Contributors, Dave
//
// The static props of a map, from its game lump 'sprp' as public/gamebspfile.h
// of the TF2 SDK lays it out: a dictionary of model names, the leaves each
// prop is in, then one record per prop whose size depends on the lump's
// version (4 to 11 and later). Every version starts with the fields read
// here at the same offsets; the record size is taken from the lump.
#pragma once

#include <string>
#include <vector>

#include "director/bsp/bsp_file.h"
#include "director/math.h"

namespace director::bsp {

// SOLID_* of public/const.h a static prop may have.
namespace solid {
constexpr int kNone = 0;
constexpr int kBbox = 2;
constexpr int kVphysics = 6;
}  // namespace solid

struct StaticProp {
	std::string model;  // e.g. "models/props_farm/wood_pile.mdl", lower case, forward slashes
	Vec3 origin;
	Vec3 angles;        // QAngle: pitch, yaw, roll
	int solid = 0;      // solid::*
};

// The props of the game lump; an empty list for a map without one.
Result<std::vector<StaticProp>> ParseStaticProps(const GameLump &lump);

// A file name as the engine's file system compares it: lower case with
// forward slashes.
std::string NormalizeGamePath(const std::string &path);

}  // namespace director::bsp
