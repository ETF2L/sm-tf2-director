// Copyright 2026 ETF2L Contributors, Dave
//
// One pass over a SourceTV demo for `tf2-director timeline`, packet frame by
// packet frame: libtfdemo keeps the entities, the userinfo table keeps the
// roster, and after each packet frame the caller sees its tick, its game
// events and the players and objective at its end, read as the plugin reads
// them live with GetEntProp.
//
// SourceTV sees every player as another player's client would, so only the
// "NonLocal" and shared tables are updated in its demos: eye angles and the
// origin come from DT_TFNonLocalPlayerExclusive, the ground from m_fFlags
// (m_hGroundEntity is local only and never changes).
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "tfdemo/bitstream.hpp"
#include "tfdemo/gameevent.hpp"
#include "tfdemo/parser.hpp"

namespace lab {

// The highest client index; player entities are 1 to this.
constexpr int kTimelineMaxClients = 101;
// The objective resource's array length and the plugin's MAX_CONTROL_POINTS.
constexpr int kTimelineMaxControlPoints = 8;
// The plugin's NO_POINT.
constexpr int kTimelineNoPoint = -1;

// TFClassType numbers of the classes the conversion tells apart.
constexpr int kClassSoldier = 3;
constexpr int kClassDemoman = 4;
constexpr int kClassMedic = 5;

// A player on RED or BLU at the end of a packet.
struct TimelinePlayer {
	int client = 0;
	int64_t team = 0;
	int64_t playerClass = 0;
	bool alive = false;
	int64_t health = 0;
	float origin[3] = {0.0f, 0.0f, 0.0f};
	float angles[2] = {0.0f, 0.0f};  // eye pitch and yaw, -180 to 180
	bool onGround = false;
	int64_t healers = 0;
	float uber = 0.0f;  // the medigun's charge, 0 to 1; 0 for everyone but medics
	bool releasing = false;  // the medic's charge is being released
	int healTarget = 0;  // the client the medigun heals, 0 for none
	bool blastJumping = false;
};

struct TimelineControlPoint {
	int64_t owner = 0;
	int64_t cappingTeam = 0;
	int64_t teamInZone = 0;
	bool locked = false;
	int64_t playersOnPoint[4] = {0, 0, 0, 0};  // players in the zone by team number 0 to 3
};

// The objective resource's points and the game rules' round state.
struct TimelineObjective {
	std::vector<TimelineControlPoint> points;
	bool roundActive = false;

	// One being captured, else one with a non-owning team in its zone, else
	// the frontline (objective.inc's Objective_ContestedPoint).
	int ContestedPoint() const;
	// The unlocked point at the boundary between the two owners
	// (Objective_FrontlinePoint).
	int FrontlinePoint() const;
};

// The players (by client, so in client order) and the objective at the end
// of one packet.
struct TimelineMoment {
	std::map<int, TimelinePlayer> players;
	TimelineObjective objective;

	// The team of a client, 0 when it is not on RED or BLU.
	int64_t TeamOf(int client) const;
};

// A player of the userinfo table.
struct RosterPlayer {
	int client = 0;
	uint16_t userId = 0;
	std::string name;
};

// Which client (entity index) each user id has, as GetClientOfUserId tells
// the plugin live; SourceTV's own client is left out.
class Roster {
public:
	// The userinfo entry at `index` changed: a player's data puts them in,
	// anything else frees its slot.
	void Update(const tfdemo::StringTable &userinfo, int index);

	bool IsClient(int client) const { return byClient_.count(client) != 0; }
	// The client of a user id, 0 when nobody has it (world, -1, gone).
	int ClientOfUser(uint16_t userId) const;
	// Every player seen in the demo, by client then user id.
	std::vector<RosterPlayer> Seen() const;

private:
	void Insert(const RosterPlayer &player);
	void Remove(int client);

	std::map<int, RosterPlayer> byClient_;
	std::map<uint16_t, int> clientOfUser_;
	std::map<uint16_t, RosterPlayer> seen_;  // every player ever seen, by user id
};

// One packet frame as the caller sees it, after all its messages are applied.
struct TimelinePacket {
	const std::string &map;
	int tick;
	float tickInterval;
	const std::vector<tfdemo::GameEvent> &events;
	const Roster &roster;
	// The players and objective at the end of the packet; empty when the
	// pass reads no entities.
	const TimelineMoment &moment;
};

// Reads the demo front to back and calls `onPacket` for every packet frame
// with a tick, until it returns false. Without `withEntities` no entity is
// decoded and every moment is empty, which is much faster when only the
// events matter. A demo not recorded by SourceTV is a LabError: a player's
// recording sees only that player.
void ReadTimelinePackets(const tfdemo::Bytes &demo, bool withEntities,
                         const std::function<bool(const TimelinePacket &)> &onPacket);

}  // namespace lab
