// Copyright 2026 ETF2L Contributors, Dave
//
// Facts as the plugin's events.inc records them, read from a demo, and the
// timeline log's lines as the plugin's track.inc writes them (flat JSON
// objects, the keys in the plugin's order).
//
// SourceTV demos carry only some of the game events the plugin hooks live:
// player_death, player_hurt, the capture and round events are there, but
// player_chargedeployed, medic_death, teamplay_point_startcapture,
// teamplay_round_active and the rocket_jump and sticky_jump events usually
// are not. Where a demo lacks one, the fact is derived from the entity state
// between two packets:
//
//   - uber_deploy: a medigun's m_bChargeRelease turning on, the patient its
//     heal target at that moment;
//   - medic_death: a player_death of a medic, charged when the medigun was
//     full in the packet before, without an attacker for afterburn deaths;
//   - cap_start: a point's m_iCappingTeam turning to a team, the cappers its
//     m_iNumTeamMembers of that team;
//   - round_active: the game rules' round state turning to RoundRunning;
//   - jump: a player_hurt a soldier did to themselves, or a demoman when it
//     left them with TF_COND_BLAST_JUMPING. Checked against the live log of
//     a bot match, this finds 97 percent of the game's jump events and
//     nothing else; the condition alone is also set by enemy explosions.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lab/timeline_demo.h"
#include "tfdemo/gameevent.hpp"

namespace lab {

// The plugin's FactKind, in its order.
enum class TimelineFactKind {
	Kill,
	Damage,
	UberDeploy,
	MedicDeath,
	CapStart,
	CapBlocked,
	Captured,
	RoundStart,
	RoundActive,
	RoundWin,
	Jump,
};

// The name FactKindName gives a kind.
const char *TimelineFactKindName(TimelineFactKind kind);

// The custom kill and crit of a kill. Every fact line carries "custom" (the
// plugin's Fact.detail, 0 unless a kill); "crit" follows it on kills only.
struct KillDetail {
	uint16_t custom = 0;
	bool crit = false;
};

struct TimelineFact {
	TimelineFactKind kind = TimelineFactKind::Kill;
	int actor = 0;
	int affected = 0;
	int64_t amount = 0;
	int point = kTimelineNoPoint;
	int64_t team = 0;
	std::optional<KillDetail> kill;
};

// Which facts the demo's own events give; the others are derived.
struct EventSources {
	bool chargeDeployed = false;
	bool medicDeath = false;
	bool startCapture = false;
	bool roundActive = false;
	bool jumps = false;

	void Note(const tfdemo::GameEvent &event);
};

// The facts of one packet's game events. `before` is the moment at the end
// of the previous packet (nullptr for the first), `now` at the end of this
// one.
std::vector<TimelineFact> FactsFromEvents(const std::vector<tfdemo::GameEvent> &events, const Roster &roster,
                                          const EventSources &sources, const TimelineMoment *before,
                                          const TimelineMoment &now);

// The facts read from how the state changed between two packets, for the
// kinds the demo has no events of; none without a previous packet.
std::vector<TimelineFact> FactsFromChanges(const EventSources &sources, const TimelineMoment *before,
                                           const TimelineMoment &now);

// The lines, without their newline. `delay` is 0: ticks are the demo's.
std::string RecordingLine(int tick, float tickInterval, const std::string &map, const std::string &file);
std::string FactLine(int tick, const TimelineFact &fact);
std::string SampleLine(int tick, const TimelinePlayer &player);
std::string ObjectiveLine(int tick, const TimelineObjective &objective);

}  // namespace lab
