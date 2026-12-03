// Copyright 2026 ETF2L Contributors, Dave
//
// Where a planned rig's camera may be and fly: free space from the players'
// positions (where a player stood, a camera fits once its box clears the
// walls there) and, where no player has been, a coarse grid of cubes whose
// centers are tested with hull traces.
// Routes through it go around walls: a search over the grid's cells, linked
// where a hull trace between them runs clear, then shortened to the fewest
// straight legs that stay clear.
//
// Its traces are hull traces, which meet the world alone and never change
// while a map runs (IsStaticTrace, world.h), so every answer is kept.
#pragma once

#include <cstdint>
#include <limits>
#include <memory>
#include <unordered_map>
#include <vector>

#include "director/math.h"

namespace director {

class World;
class Snapshots;
class TraceMemo;

// A cell of the grid.
struct GridCell {
	int x = 0;
	int y = 0;
	int z = 0;
	bool operator==(const GridCell &other) const { return x == other.x && y == other.y && z == other.z; }
};

// What a director step lets its route searches spend: its traces (the
// step's TraceMemo, nullptr for no limit) and the grid cells they expand,
// counted down by every search.
struct RouteBudget {
	const TraceMemo *traces = nullptr;
	int cellsLeft = std::numeric_limits<int>::max();

	// True once the step's traces reached their budget or no cell is left.
	bool IsSpent() const;
};

class FreeSpace {
public:
	// cell: the grid's spacing; hull: half the size of the box that must fit.
	// With coarseFactor above 1, a second grid of cells that many times as
	// large finds the long ways the fine grid's search budget cannot.
	FreeSpace(float cell, float hull, int coarseFactor = 1);
	FreeSpace(const FreeSpace &) = delete;
	FreeSpace &operator=(const FreeSpace &) = delete;
	FreeSpace(FreeSpace &&) = default;
	FreeSpace &operator=(FreeSpace &&) = default;

	// Forgets the players' positions and every trace (a new map).
	void Clear();

	// Marks where the players stood from their samples after the last tick
	// taken, up to tick: their bodies from the feet to the eyes are free.
	void AddPlayersUpTo(const Snapshots &snapshots, int tick);
	int PlayersTakenUpTo() const { return playersTakenUpTo_; }
	// Marks one player position (the origin, at the feet): each body point's
	// cell takes it unless the cell has a player's point already or was
	// tested free at its center (its links stay true then); a cell tested
	// solid takes it, to be tested again there, and forgets its links.
	void AddPlayerAt(Vec3 origin);

	// The cell of a point; a coordinate beyond 2^17 cells from 0 (or NaN)
	// takes the outermost cell, far outside any world.
	GridCell CellOf(Vec3 point) const;
	Vec3 CenterOf(GridCell cell) const;
	// True if a camera fits somewhere in the cell; point receives where: a
	// player's position in it when the hull test there runs clear, else its
	// center when the hull test there does.
	bool IsFree(GridCell cell, const World &world, Vec3 &point);
	// True if the box flies from from to to without touching the world.
	bool IsClear(Vec3 from, Vec3 to, const World &world) const;
	// True if the box fits at point.
	bool Fits(Vec3 point, const World &world) const;
	// A place for the box at or near point: point when it fits, else the
	// nearest free cell's place within two cells. Returns false if none.
	bool NearestFit(Vec3 point, const World &world, Vec3 &place);

	// A route from from to to around walls, from's position first and to's
	// last, with as few straight legs as stay clear. Returns false when
	// neither grid has a way within its search budget (maxCells each), or
	// once the director step's budget is spent (nullptr: none): the search
	// stops then, and the shortening keeps the legs it has. Every cell the
	// search expands is taken from budget's cells.
	bool Route(Vec3 from, Vec3 to, const World &world, int maxCells, std::vector<Vec3> &route,
	           RouteBudget *budget = nullptr);
	// The route searches the step's budget stopped, on both grids.
	long StoppedSearches() const { return stoppedSearches_ + (coarser_ ? coarser_->StoppedSearches() : 0); }
	// The route's length.
	static float LengthOf(const std::vector<Vec3> &route);

	// The cells known from players and from traces.
	int PlayerCellCount() const { return playerCells_; }
	int TracedCellCount() const { return tracedCells_; }

private:
	// Player: a player's point, not yet tested with the box; Free and Solid:
	// tested. A cell's point never changes once links were traced from it
	// (only Free cells are linked).
	enum class CellState : uint8_t { Unknown, Player, Free, Solid };
	struct CellInfo {
		CellState state = CellState::Unknown;
		Vec3 point;
		bool hasPlayer = false;  // a player's point was taken for the cell
	};

	static uint64_t KeyOf(GridCell cell);
	// The key of the link between two neighbor cells, the same both ways.
	static uint64_t LinkKeyOf(GridCell from, GridCell to);
	// Forgets the links traced from a cell to its 26 neighbors.
	void EraseLinksOf(GridCell cell);
	CellInfo &InfoOf(GridCell cell);
	bool IsLinkClear(GridCell from, Vec3 fromPoint, GridCell to, Vec3 toPoint, const World &world);
	// The free cell nearest the point that sees it with a clear hull, within
	// two cells; returns false if none.
	bool NearestFreeCell(Vec3 point, const World &world, GridCell &cell, Vec3 &cellPoint);
	void Shorten(std::vector<Vec3> &route, const World &world, const RouteBudget *budget) const;
	bool RouteOnGrid(Vec3 from, Vec3 to, const World &world, int maxCells, std::vector<Vec3> &route,
	                 RouteBudget *budget);

	float cell_;
	float hull_;
	int playersTakenUpTo_ = 0;
	int playerCells_ = 0;
	int tracedCells_ = 0;
	long stoppedSearches_ = 0;
	std::unordered_map<uint64_t, CellInfo> cells_;
	// The links traced between two cells, by the pair's keys.
	std::unordered_map<uint64_t, bool> links_;
	std::unique_ptr<FreeSpace> coarser_;
};

}  // namespace director
