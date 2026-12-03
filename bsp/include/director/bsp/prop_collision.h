// Copyright 2026 ETF2L Contributors, Dave
//
// The static props of a map as collision: every convex piece of each prop's
// collision model (or its hull box) in world space as the planes of a convex
// polytope, found through a bounding volume hierarchy over the pieces' boxes.
//
// A trace clips each piece like the world clips a brush (ConvexClip of
// trace_info.h, Quake 2's CM_ClipBoxToBrush): a box pushes each plane out by its extent along the plane's normal. For
// boxes each piece also has bevel planes, the axial ones and those along each
// edge crossed with each axis, so the pushed planes bound the exact Minkowski
// sum of box and piece; rays skip the bevels, except on a piece whose faces
// bound no volume (a zero-size or flat hull). That approximates the engine,
// which traces props through its physics (vphysics' own ray and box sweeps)
// with other epsilons, so ends differ by fractions of a unit.
//
// How the engine places a prop: the .mdl's hull box for SOLID_BBOX, axis
// aligned around its origin, and the .phy's first solid for SOLID_VPHYSICS,
// rotated by AngleMatrix of its angles. A SOLID_VPHYSICS prop whose model
// has no .phy is not solid in the game (left out: with their hull boxes,
// cp_metalworks_f7's wide rig matched the plugin's replay less often); one
// whose .phy this reader cannot parse takes its rotated hull box. Props
// without a readable .mdl and SOLID_NONE props are left out.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "director/bsp/game_files.h"
#include "director/bsp/static_props.h"
#include "director/bsp/trace_info.h"
#include "director/math.h"

namespace director::bsp {

// What became of a map's static props.
struct PropStats {
	int total = 0;         // in the game lump
	int notSolid = 0;      // SOLID_NONE, or another solid type the engine does not trace
	int collisionModel = 0;  // SOLID_VPHYSICS with its .phy
	int hullBox = 0;       // SOLID_BBOX
	int noCollisionModel = 0;  // SOLID_VPHYSICS whose model has no .phy: left out, as the engine does
	int hullFallback = 0;  // SOLID_VPHYSICS whose .phy does not parse here, as their hull box
	int missingModel = 0;  // solid, but their .mdl could not be read: left out
	size_t pieces = 0;     // convex pieces in the world
	size_t piecesWithoutVolume = 0;  // whose faces bound no volume: rays clip their bevels too
	size_t planes = 0;
	size_t unreadablePakEntries = 0;  // pakfile entries of an unsupported compression
};

// The ray or box of one trace, as the BSP world has it.
struct PropRay {
	Vec3 start;  // the box's center
	Vec3 delta;
	Vec3 extents;
	bool isPoint = true;
};

class PropCollision {
public:
	static PropCollision Build(const std::vector<StaticProp> &props, const GameFiles &files);

	// Clips the ray into the trace: a piece hit before the trace's fraction
	// shortens it, a start inside a piece sets startSolid and fraction 0 (and
	// allSolid when the trace does not get out).
	void Clip(const PropRay &ray, detail::TraceResult &trace) const;

	const PropStats &Stats() const { return stats_; }

private:
	struct Plane {
		Vec3 normal;
		float dist = 0.0f;
		bool isBevel = false;
	};
	struct Piece {
		Vec3 mins, maxs;
		size_t firstPlane = 0;
		size_t planeCount = 0;
		bool raysClipBevels = false;  // its faces do not bound a volume
	};
	// A node of the hierarchy: a leaf lists pieces [first, first + count) of
	// pieceOrder_, an inner node has its children at index + 1 and `second`.
	struct Node {
		Vec3 mins, maxs;
		size_t first = 0;
		size_t count = 0;  // 0 for an inner node
		size_t second = 0;
	};

	PropCollision() = default;
	void AddPiece(const std::vector<Vec3> &vertices, const std::vector<std::array<uint16_t, 3>> &triangles);
	void AddBox(Vec3 mins, Vec3 maxs, const float rotation[3][3], Vec3 origin);
	size_t BuildNodes(size_t first, size_t count);
	void ClipPiece(const Piece &piece, const PropRay &ray, Vec3 end, detail::TraceResult &trace) const;

	std::vector<Plane> planes_;
	std::vector<Piece> pieces_;
	std::vector<size_t> pieceOrder_;
	std::vector<Node> nodes_;
	PropStats stats_;
};

}  // namespace director::bsp
