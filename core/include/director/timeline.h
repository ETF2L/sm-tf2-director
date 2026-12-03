// Copyright 2026 ETF2L Contributors, Dave
//
// The timeline (timeline.inc): what happened on the server, stamped with the
// server tick and kept in tick order. The director reads it at the broadcast
// tick, so every fact ahead of that tick is future spectators have not seen
// yet.
//
// Like every record of this library, a Fact starts zeroed, as a SourcePawn
// local does.
#pragma once

#include <string_view>
#include <vector>

namespace director {

enum class FactKind {
	Kill,         // actor killed affected, amount is the assister or 0, detail the customkill
	Damage,       // actor damaged affected by amount
	UberDeploy,   // actor (medic) deployed uber on affected (patient)
	MedicDeath,   // actor killed affected (medic), amount is the charge percent
	CapStart,     // team started capturing point, amount is the capper count
	CapBlocked,   // actor blocked a capture of point
	Captured,     // team captured point
	RoundStart,
	RoundActive,
	RoundWin,     // team won the round
	Jump,         // actor rocket or sticky jumped
};

// The name the timeline log uses for kind (FactKindName).
const char *FactKindName(FactKind kind);
// The kind of a log name (replay.inc's FactKindFromName). Returns false for
// an unknown name and leaves kind alone.
bool FactKindFromName(std::string_view name, FactKind &kind);

struct Fact {
	int tick = 0;
	FactKind kind = FactKind::Kill;
	int actor = 0;     // acting player or 0
	int affected = 0;  // affected player or 0
	int amount = 0;    // kind specific number
	int point = 0;     // control point index or -1
	int team = 0;      // team number or 0
	int detail = 0;    // kind specific detail, 0 when unused

	// Fact.Set: every field, detail 0.
	void Set(int tick, FactKind kind, int actor, int affected, int amount, int point, int team);
};

class Timeline {
public:
	void Clear() { facts_.clear(); }
	// Adds a fact in tick order: the game delivers events in order, so a fact
	// is appended; an older one (a late add, two logs one after the other) is
	// inserted after the facts of its tick and older ones.
	void Add(const Fact &fact);
	int Length() const { return static_cast<int>(facts_.size()); }
	// The fact at index, 0 to Length() - 1; throws std::logic_error for any
	// other index.
	const Fact &Get(int index) const;
	// Drops every fact older than tick.
	void Prune(int tick);
	// Index of the first fact at or after tick, or Length() if there is none.
	int FirstIndexAtOrAfter(int tick) const;

private:
	std::vector<Fact> facts_;
};

}  // namespace director
