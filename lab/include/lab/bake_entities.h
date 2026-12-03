// Copyright 2026 ETF2L Contributors, Dave
//
// The demo side of the bake, on libtfdemo: the rig entities' entries
// appended to an SVC_PacketEntities message, the players' simulation ticks,
// and the director events as game events.
//
// libtfdemo's encoder writes whole messages and its pose splice moves
// entities the demo has; an entity entering at a new index inside the
// demo's own message, every other bit kept, is not in its API (its packet
// entities codec is internal). So the entry list is walked here with its
// public decode_props, and the new entries are written after the last one
// with its bit writer and encode_props, as SV_WriteDeltaHeader writes them.
#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <vector>

#include "director/shots.h"
#include "tfdemo/encoder.hpp"
#include "tfdemo/gameevent.hpp"
#include "tfdemo/parser.hpp"

namespace lab {

// Where the entries of a message's entity data end (the explicit deletions
// of a delta follow) and the index of its last entry, -1 without any.
struct EntityListEnd {
	size_t bit = 0;
	int lastIndex = -1;
};

// Walks the entries of the message, which applies to `before`; a
// ParseError when it cannot be read.
EntityListEnd FindEntityListEnd(const tfdemo::PacketEntitiesMessage &message, const tfdemo::EntityState &before);

// A rig entity at one frame.
struct RigEntityState {
	int entity = 0;
	tfdemo::Vector origin;
	tfdemo::Vector angles;
	int simulationTick = 0;
	int interpolationFrame = 0;
};

// Entries to append, already encoded, by ascending index.
struct RigEntries {
	tfdemo::BitWriter bits;
	int count = 0;
};

// Writes the rig entities' entries frame by frame: an Enter with every
// property the plugin's entity sets in the first message and after every
// full update, then a Delta of what changed since.
class RigEntityWriter {
public:
	explicit RigEntityWriter(int modelIndex) : modelIndex_(modelIndex) {}

	// The entries for the message at the server tick its frame carries,
	// after its own last entry `afterIndex` (states ascending by entity, all
	// above it). Throws LabError when the demo has no rig class or it lacks
	// a property.
	RigEntries Entries(const tfdemo::PacketEntitiesMessage &message, int afterIndex,
	                   const std::vector<RigEntityState> &states, const tfdemo::SendTableRegistry &classes,
	                   int serverTick);

private:
	struct Sent {
		tfdemo::Vector origin;
		tfdemo::Vector angles;
		int simulationValue = 0;
		int interpolationFrame = 0;
	};

	int modelIndex_;
	std::map<int, Sent> sent_;  // by entity, since it entered
};

// The message with the entries appended after its own (its last entry's
// index `end.lastIndex`), its entry count and its max entries raised to hold
// highestEntity.
tfdemo::PacketEntitiesMessage AppendEntityEntries(const tfdemo::PacketEntitiesMessage &message,
                                                  const EntityListEnd &end, const RigEntries &entries,
                                                  int highestEntity);

// The players' simulation ticks, read from their m_flSimulationTime as the
// client reads it (RecvProxy_SimulationTime) when it is sent.
class PlayerClock {
public:
	void Update(const tfdemo::ParserState &state);
	std::optional<int> SimulationTick(int player) const;
	// The newest of the players in the PVS.
	std::optional<int> Newest() const;

private:
	struct Clock {
		int value = -1;
		int tick = 0;
		bool inPvs = false;
	};
	std::map<int, Clock> players_;
};

// "hltv_chase" or "hltv_fixed".
const char *EventNameOf(const director::Broadcast &broadcast);
// The broadcast as the game event SourceTV Manager fires (cinema.inc's
// CreateBroadcastEvent), with the demo's descriptor; LabError when the demo
// does not declare it or its keys.
tfdemo::GameEvent DirectorEvent(const director::Broadcast &broadcast, const tfdemo::GameEventList &list);

}  // namespace lab
