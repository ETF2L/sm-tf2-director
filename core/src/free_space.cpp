// Copyright 2026 ETF2L Contributors, Dave
#include "director/free_space.h"

#include <cmath>
#include <queue>

#include "director/rig_math.h"
#include "director/snapshots.h"
#include "director/trace_memo.h"
#include "director/world.h"

namespace director {

namespace {

// Points of a standing player's body that are free: feet, chest and eyes
// above the origin (the player's hull is 82 units high, its eyes at 68).
constexpr float kBodyHeights[] = {12.0f, 40.0f, 68.0f};

constexpr int kCoordinateBits = 18;
// The search weighs the distance left this much more than the way so far: a
// way a little longer than the shortest, found with far fewer cells (the
// route is shortened afterwards anyway).
constexpr float kHeuristicWeight = 2.0f;
constexpr int64_t kCoordinateOffset = int64_t{1} << (kCoordinateBits - 1);

// A link between two neighbor cells: the lower cell's key and the direction
// to the other, one of 27.
uint64_t LinkKeyFrom(uint64_t lowerKey, int dx, int dy, int dz) {
	return lowerKey * 32u + static_cast<uint64_t>((dx + 1) * 9 + (dy + 1) * 3 + (dz + 1));
}

struct OpenEntry {
	float estimate = 0.0f;
	uint64_t key = 0;
	bool operator>(const OpenEntry &other) const { return estimate > other.estimate; }
};

struct SearchNode {
	GridCell cell;
	Vec3 point;
	float cost = 0.0f;
	uint64_t parent = 0;
	bool hasParent = false;
	bool closed = false;
};

// The cell index of a coordinate, within the indices a key holds. The
// extension takes any finite player position, and one far beyond the world
// must neither overflow the int conversion nor a neighbor's index; a world
// spans a few hundred cells, so for it the clamp never applies.
constexpr int kMaxCellIndex = static_cast<int>(kCoordinateOffset) - 1;

int CellIndexOf(float coordinate, float cell) {
	float index = std::floor(coordinate / cell);
	if (!(index >= static_cast<float>(-kMaxCellIndex))) {
		return -kMaxCellIndex;
	}
	if (index > static_cast<float>(kMaxCellIndex)) {
		return kMaxCellIndex;
	}
	return static_cast<int>(index);
}

bool IsRouteBudgetSpent(const RouteBudget *budget) {
	return budget != nullptr && budget->IsSpent();
}

}  // namespace

bool RouteBudget::IsSpent() const {
	return cellsLeft <= 0 || (traces != nullptr && traces->IsSpent());
}

FreeSpace::FreeSpace(float cell, float hull, int coarseFactor) : cell_(cell), hull_(hull) {
	if (coarseFactor > 1) {
		coarser_ = std::make_unique<FreeSpace>(cell * static_cast<float>(coarseFactor), hull);
	}
}

void FreeSpace::Clear() {
	if (coarser_) {
		coarser_->Clear();
	}
	cells_.clear();
	links_.clear();
	playersTakenUpTo_ = 0;
	playerCells_ = 0;
	tracedCells_ = 0;
	stoppedSearches_ = 0;
}

void FreeSpace::AddPlayersUpTo(const Snapshots &snapshots, int tick) {
	if (tick <= playersTakenUpTo_) {
		return;
	}

	std::vector<PlayerSample> samples;
	for (int client = 1; client <= kMaxPlayers; client++) {
		samples.clear();
		snapshots.AppendBetween(client, playersTakenUpTo_, tick, samples);
		for (const PlayerSample &sample : samples) {
			if (sample.alive && sample.team >= kTeamRed) {
				AddPlayerAt(sample.origin);
			}
		}
	}
	playersTakenUpTo_ = tick;
}

void FreeSpace::AddPlayerAt(Vec3 origin) {
	if (coarser_) {
		coarser_->AddPlayerAt(origin);
	}
	for (float height : kBodyHeights) {
		Vec3 point{origin.x, origin.y, origin.z + height};
		GridCell cell = CellOf(point);
		CellInfo &info = InfoOf(cell);
		if (info.hasPlayer) {
			continue;
		}
		info.hasPlayer = true;
		playerCells_++;
		// A cell tested free keeps the point its links were traced from.
		if (info.state == CellState::Free) {
			continue;
		}
		// A solid cell may be free at the player's point: tested anew there,
		// without the links of its old point.
		if (info.state == CellState::Solid) {
			EraseLinksOf(cell);
		}
		info.state = CellState::Player;
		info.point = point;
	}
}

uint64_t FreeSpace::LinkKeyOf(GridCell from, GridCell to) {
	uint64_t fromKey = KeyOf(from), toKey = KeyOf(to);
	return fromKey < toKey ? LinkKeyFrom(fromKey, to.x - from.x, to.y - from.y, to.z - from.z)
	                       : LinkKeyFrom(toKey, from.x - to.x, from.y - to.y, from.z - to.z);
}

void FreeSpace::EraseLinksOf(GridCell cell) {
	for (int dx = -1; dx <= 1; dx++) {
		for (int dy = -1; dy <= 1; dy++) {
			for (int dz = -1; dz <= 1; dz++) {
				if (dx == 0 && dy == 0 && dz == 0) {
					continue;
				}
				links_.erase(LinkKeyOf(cell, {cell.x + dx, cell.y + dy, cell.z + dz}));
			}
		}
	}
}

GridCell FreeSpace::CellOf(Vec3 point) const {
	return {CellIndexOf(point.x, cell_), CellIndexOf(point.y, cell_), CellIndexOf(point.z, cell_)};
}

Vec3 FreeSpace::CenterOf(GridCell cell) const {
	return {(static_cast<float>(cell.x) + 0.5f) * cell_, (static_cast<float>(cell.y) + 0.5f) * cell_,
	        (static_cast<float>(cell.z) + 0.5f) * cell_};
}

uint64_t FreeSpace::KeyOf(GridCell cell) {
	uint64_t x = static_cast<uint64_t>(cell.x + kCoordinateOffset) & ((uint64_t{1} << kCoordinateBits) - 1);
	uint64_t y = static_cast<uint64_t>(cell.y + kCoordinateOffset) & ((uint64_t{1} << kCoordinateBits) - 1);
	uint64_t z = static_cast<uint64_t>(cell.z + kCoordinateOffset) & ((uint64_t{1} << kCoordinateBits) - 1);
	return (x << (2 * kCoordinateBits)) | (y << kCoordinateBits) | z;
}

FreeSpace::CellInfo &FreeSpace::InfoOf(GridCell cell) {
	return cells_[KeyOf(cell)];
}

bool FreeSpace::Fits(Vec3 point, const World &world) const {
	return RigBoxFits(world, point, hull_);
}

bool FreeSpace::IsClear(Vec3 from, Vec3 to, const World &world) const {
	Vec3 mins{-hull_, -hull_, -hull_};
	Vec3 maxs{hull_, hull_, hull_};
	return !world.TraceHull(from, to, mins, maxs, Mask::SolidBrushOnly).hit;
}

bool FreeSpace::IsFree(GridCell cell, const World &world, Vec3 &point) {
	CellInfo &info = InfoOf(cell);
	// A player's body is narrower and lower than the camera's box may be: the
	// box has to fit at the player's point too, else at the cell's center.
	bool fitsAtPlayer = info.state == CellState::Player && Fits(info.point, world);
	if (info.state == CellState::Unknown || (info.state == CellState::Player && !fitsAtPlayer)) {
		Vec3 center = CenterOf(cell);
		info.state = Fits(center, world) ? CellState::Free : CellState::Solid;
		info.point = center;
		tracedCells_++;
	} else if (fitsAtPlayer) {
		info.state = CellState::Free;
	}
	point = info.point;
	return info.state != CellState::Solid;
}

bool FreeSpace::IsLinkClear(GridCell from, Vec3 fromPoint, GridCell to, Vec3 toPoint, const World &world) {
	uint64_t key = LinkKeyOf(from, to);
	auto found = links_.find(key);
	if (found != links_.end()) {
		return found->second;
	}
	bool clear = IsClear(fromPoint, toPoint, world);
	links_.emplace(key, clear);
	return clear;
}

bool FreeSpace::NearestFreeCell(Vec3 point, const World &world, GridCell &cell, Vec3 &cellPoint) {
	GridCell center = CellOf(point);
	float bestDistance = -1.0f;
	for (int radius = 0; radius <= 2 && bestDistance < 0.0f; radius++) {
		for (int dx = -radius; dx <= radius; dx++) {
			for (int dy = -radius; dy <= radius; dy++) {
				for (int dz = -radius; dz <= radius; dz++) {
					bool onShell = std::abs(dx) == radius || std::abs(dy) == radius || std::abs(dz) == radius;
					if (!onShell) {
						continue;
					}
					GridCell candidate{center.x + dx, center.y + dy, center.z + dz};
					Vec3 candidatePoint;
					if (!IsFree(candidate, world, candidatePoint)) {
						continue;
					}
					float distance = Distance(point, candidatePoint);
					if ((bestDistance < 0.0f || distance < bestDistance) && IsClear(point, candidatePoint, world)) {
						bestDistance = distance;
						cell = candidate;
						cellPoint = candidatePoint;
					}
				}
			}
		}
	}
	return bestDistance >= 0.0f;
}

bool FreeSpace::NearestFit(Vec3 point, const World &world, Vec3 &place) {
	if (Fits(point, world)) {
		place = point;
		return true;
	}
	GridCell center = CellOf(point);
	float bestDistance = -1.0f;
	for (int dx = -2; dx <= 2; dx++) {
		for (int dy = -2; dy <= 2; dy++) {
			for (int dz = -2; dz <= 2; dz++) {
				Vec3 candidate;
				if (!IsFree({center.x + dx, center.y + dy, center.z + dz}, world, candidate)) {
					continue;
				}
				float distance = Distance(point, candidate);
				if (bestDistance < 0.0f || distance < bestDistance) {
					bestDistance = distance;
					place = candidate;
				}
			}
		}
	}
	return bestDistance >= 0.0f;
}

bool FreeSpace::Route(Vec3 from, Vec3 to, const World &world, int maxCells, std::vector<Vec3> &route,
                      RouteBudget *budget) {
	route.clear();
	if (IsClear(from, to, world)) {
		route = {from, to};
		return true;
	}
	return RouteOnGrid(from, to, world, maxCells, route, budget) ||
	       (coarser_ && coarser_->RouteOnGrid(from, to, world, maxCells, route, budget));
}

bool FreeSpace::RouteOnGrid(Vec3 from, Vec3 to, const World &world, int maxCells, std::vector<Vec3> &route,
                            RouteBudget *budget) {
	route.clear();
	if (IsRouteBudgetSpent(budget)) {
		stoppedSearches_++;
		return false;
	}

	GridCell startCell, goalCell;
	Vec3 startPoint, goalPoint;
	if (!NearestFreeCell(from, world, startCell, startPoint) || !NearestFreeCell(to, world, goalCell, goalPoint)) {
		return false;
	}

	std::unordered_map<uint64_t, SearchNode> nodes;
	std::priority_queue<OpenEntry, std::vector<OpenEntry>, std::greater<OpenEntry>> open;
	uint64_t startKey = KeyOf(startCell);
	uint64_t goalKey = KeyOf(goalCell);
	nodes[startKey] = SearchNode{startCell, startPoint, 0.0f, 0, false, false};
	open.push({kHeuristicWeight * Distance(startPoint, goalPoint), startKey});

	int expanded = 0;
	bool reached = false;
	while (!open.empty() && expanded < maxCells) {
		if (IsRouteBudgetSpent(budget)) {
			stoppedSearches_++;
			return false;
		}
		OpenEntry entry = open.top();
		open.pop();
		SearchNode &node = nodes[entry.key];
		if (node.closed) {
			continue;
		}
		node.closed = true;
		expanded++;
		if (budget != nullptr) {
			budget->cellsLeft--;
		}
		if (entry.key == goalKey) {
			reached = true;
			break;
		}

		GridCell cell = node.cell;
		Vec3 point = node.point;
		float cost = node.cost;
		for (int dx = -1; dx <= 1; dx++) {
			for (int dy = -1; dy <= 1; dy++) {
				for (int dz = -1; dz <= 1; dz++) {
					if (dx == 0 && dy == 0 && dz == 0) {
						continue;
					}
					GridCell next{cell.x + dx, cell.y + dy, cell.z + dz};
					uint64_t nextKey = KeyOf(next);
					auto known = nodes.find(nextKey);
					if (known != nodes.end() && known->second.closed) {
						continue;
					}
					Vec3 nextPoint;
					if (!IsFree(next, world, nextPoint)) {
						continue;
					}
					float nextCost = cost + Distance(point, nextPoint);
					if (known != nodes.end() && known->second.cost <= nextCost) {
						continue;
					}
					if (!IsLinkClear(cell, point, next, nextPoint, world)) {
						continue;
					}
					nodes[nextKey] = SearchNode{next, nextPoint, nextCost, entry.key, true, false};
					open.push({nextCost + kHeuristicWeight * Distance(nextPoint, goalPoint), nextKey});
				}
			}
		}
	}
	if (!reached) {
		return false;
	}

	std::vector<Vec3> reversed{to};
	for (uint64_t key = goalKey;;) {
		const SearchNode &node = nodes[key];
		reversed.push_back(node.point);
		if (!node.hasParent) {
			break;
		}
		key = node.parent;
	}
	reversed.push_back(from);
	route.assign(reversed.rbegin(), reversed.rend());
	Shorten(route, world, budget);
	return true;
}

void FreeSpace::Shorten(std::vector<Vec3> &route, const World &world, const RouteBudget *budget) const {
	if (route.size() <= 2) {
		return;
	}

	std::vector<Vec3> shortened{route.front()};
	size_t at = 0;
	while (at + 1 < route.size()) {
		size_t farthest = at + 1;
		// With the trace budget spent, the legs left stay as the search found
		// them: neighbors on the route are linked clear.
		for (size_t next = route.size() - 1; next > at + 1 && !IsRouteBudgetSpent(budget); next--) {
			if (IsClear(route[at], route[next], world)) {
				farthest = next;
				break;
			}
		}
		shortened.push_back(route[farthest]);
		at = farthest;
	}
	route = shortened;
}

float FreeSpace::LengthOf(const std::vector<Vec3> &route) {
	float length = 0.0f;
	for (size_t index = 1; index < route.size(); index++) {
		length += Distance(route[index - 1], route[index]);
	}
	return length;
}

}  // namespace director
