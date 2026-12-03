// Copyright 2026 ETF2L Contributors, Dave
//
// What collision needs of a prop's model files: the hull box of its .mdl
// (studiohdr_t of public/studio.h) and the convex pieces of its .phy, the
// "collide" format the engine's physics loads: a phyheader_t
// (public/phyfile.h), then per solid its size and either a VPHY header in
// front of an IVP compact surface or a legacy compact surface directly. Each
// surface holds a tree of ledges whose leaves are convex polytopes of
// triangles over points in IVP units (meters, y down). Layout as Crowbar's
// and SourceIO's .phy readers describe it.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "director/bsp/bsp_file.h"
#include "director/math.h"

namespace director::bsp {

// studiohdr_t's hull_min and hull_max.
struct ModelHull {
	Vec3 mins, maxs;
};

Result<ModelHull> ParseModelHull(const std::vector<uint8_t> &bytes);

// One convex ledge of a collision model in model space (inches, the engine's
// axes).
struct ConvexPiece {
	std::vector<Vec3> vertices;
	std::vector<std::array<uint16_t, 3>> triangles;  // into vertices
};

struct CollisionModel {
	std::vector<ConvexPiece> pieces;
	Vec3 mins, maxs;  // the bounds of every piece's vertices
};

// The first solid of the .phy, the one the engine traces static props
// against. Its ledge tree must be a tree (no node reached twice), and its
// ledges and triangles stay within caps far above the game's own models
// (prop_model.cpp); anything else is an error.
Result<CollisionModel> ParseCollisionModel(const std::vector<uint8_t> &bytes);

// An IVP position in Source units, as Crowbar's and SourceIO's .phy readers
// convert it: meters to inches, IVP's y down to z up.
inline Vec3 IvpToHammer(float x, float y, float z) {
	constexpr float kInchesPerMeter = 1.0f / 0.0254f;
	return {x * kInchesPerMeter, z * kInchesPerMeter, -y * kInchesPerMeter};
}

}  // namespace director::bsp
