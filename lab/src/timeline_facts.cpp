// Copyright 2026 ETF2L Contributors, Dave
//
// The facts of a demo's packets and the timeline log's lines.
#include "lab/timeline_facts.h"

#include <cinttypes>
#include <cstdarg>
#include <cstdio>
#include <string_view>

#include "lab/printf_format.h"

namespace lab {

namespace {

// player_death's crit_type of a full crit; 1 is a mini-crit.
constexpr uint16_t kCritTypeFull = 2;
// player_death's customkill of an afterburn death, whose medic_death names
// no attacker.
constexpr uint16_t kCustomKillBurning = 6;
// death_flags of a spy's feigned death with the Dead Ringer.
constexpr uint16_t kDeathFlagDeadRinger = 32;
// A medigun at this charge or more counts as charged.
constexpr float kFullCharge = 0.995f;

// The event values as the Rust tool's generated events read them: a key the
// event does not declare is 0; shorts as their 16 bits, bytes unsigned.
uint16_t ShortOf(const tfdemo::GameEvent &event, std::string_view key) {
	return static_cast<uint16_t>(event.get_int(key, 0));
}
uint8_t ByteOf(const tfdemo::GameEvent &event, std::string_view key) {
	return static_cast<uint8_t>(event.get_int(key, 0));
}
bool BoolOf(const tfdemo::GameEvent &event, std::string_view key) {
	return event.has(key) && event.get_bool(key);
}
// The length in bytes the plugin's strlen gives.
size_t TextLengthOf(const tfdemo::GameEvent &event, std::string_view key) {
	return event.has(key) ? event.get_string(key).size() : 0;
}

TimelineFact MakeFact(TimelineFactKind kind, int actor, int affected, int64_t amount, int64_t team) {
	TimelineFact fact;
	fact.kind = kind;
	fact.actor = actor;
	fact.affected = affected;
	fact.amount = amount;
	fact.team = team;
	return fact;
}

TimelineFact AtPoint(TimelineFact fact, int point) {
	fact.point = point;
	return fact;
}

// Turning one packet's game events into facts.
class PacketEvents {
public:
	PacketEvents(const Roster &roster, const EventSources &sources, const TimelineMoment *before,
	             const TimelineMoment &now)
	    : roster_(roster), sources_(sources), before_(before), now_(now) {}

	void AddFactsOf(const tfdemo::GameEvent &event, std::vector<TimelineFact> &facts) const {
		const std::string &name = event.name();
		if (name == "player_death") {
			AddDeath(event, facts);
		} else if (name == "player_hurt") {
			AddHurt(event, facts);
		} else if (name == "player_chargedeployed") {
			AddPlayerFact(TimelineFactKind::UberDeploy, Client(event, "userid"), Client(event, "targetid"), facts);
		} else if (name == "medic_death") {
			AddMedicDeath(event, facts);
		} else if (name == "teamplay_point_startcapture") {
			const int64_t cappers = static_cast<int64_t>(TextLengthOf(event, "cappers"));
			facts.push_back(AtPoint(MakeFact(TimelineFactKind::CapStart, 0, 0, cappers, ByteOf(event, "capteam")),
			                        ByteOf(event, "cp")));
		} else if (name == "teamplay_capture_blocked") {
			const int blocker = ByteOf(event, "blocker");
			if (roster_.IsClient(blocker)) {
				facts.push_back(AtPoint(MakeFact(TimelineFactKind::CapBlocked, blocker, 0, 0, TeamOf(blocker)),
				                        ByteOf(event, "cp")));
			}
		} else if (name == "teamplay_point_captured") {
			facts.push_back(
			    AtPoint(MakeFact(TimelineFactKind::Captured, 0, 0, 0, ByteOf(event, "team")), ByteOf(event, "cp")));
		} else if (name == "teamplay_round_start") {
			facts.push_back(MakeFact(TimelineFactKind::RoundStart, 0, 0, 0, 0));
		} else if (name == "teamplay_round_active") {
			facts.push_back(MakeFact(TimelineFactKind::RoundActive, 0, 0, 0, 0));
		} else if (name == "teamplay_round_win") {
			facts.push_back(MakeFact(TimelineFactKind::RoundWin, 0, 0, 0, ByteOf(event, "team")));
		} else if (name == "rocket_jump" || name == "sticky_jump") {
			AddPlayerFact(TimelineFactKind::Jump, Client(event, "userid"), 0, facts);
		}
	}

private:
	// The client of an event's user id, as GetClientOfUserId; 0 for none.
	int Client(const tfdemo::GameEvent &event, std::string_view key) const {
		return roster_.ClientOfUser(ShortOf(event, key));
	}

	// The team of a client now, or before for a client who just left RED or
	// BLU; 0 when neither.
	int64_t TeamOf(int client) const {
		const int64_t team = now_.TeamOf(client);
		if (team != 0 || before_ == nullptr) {
			return team;
		}
		return before_->TeamOf(client);
	}

	// A fact of the actor's team; none without an actor.
	void AddPlayerFact(TimelineFactKind kind, int actor, int affected, std::vector<TimelineFact> &facts) const {
		if (actor == 0) {
			return;
		}
		facts.push_back(MakeFact(kind, actor, affected, 0, TeamOf(actor)));
	}

	void AddMedicDeath(const tfdemo::GameEvent &event, std::vector<TimelineFact> &facts) const {
		const int medic = Client(event, "userid");
		if (medic == 0) {
			return;
		}
		const int64_t charge = BoolOf(event, "charged") ? 100 : 0;
		facts.push_back(MakeFact(TimelineFactKind::MedicDeath, Client(event, "attacker"), medic, charge, TeamOf(medic)));
	}

	// The kill, unless it was a suicide, by the world or a spy's feigned
	// death with the Dead Ringer (as the plugin skips it), after the medic's
	// derived medic_death, which the game sends just before player_death.
	void AddDeath(const tfdemo::GameEvent &event, std::vector<TimelineFact> &facts) const {
		const int victim = Client(event, "userid");
		const int attacker = Client(event, "attacker");
		if (victim == 0 || (ShortOf(event, "death_flags") & kDeathFlagDeadRinger) != 0) {
			return;
		}

		const uint16_t customKill = ShortOf(event, "customkill");
		if (!sources_.medicDeath) {
			AddDerivedMedicDeath(victim, customKill == kCustomKillBurning ? 0 : attacker, facts);
		}
		if (attacker == 0 || attacker == victim) {
			return;
		}
		TimelineFact kill =
		    MakeFact(TimelineFactKind::Kill, attacker, victim, Client(event, "assister"), TeamOf(attacker));
		kill.kill = KillDetail{customKill, ShortOf(event, "crit_type") == kCritTypeFull};
		facts.push_back(kill);
	}

	// The damage by another player, or the derived jump of a player who
	// damaged themselves.
	void AddHurt(const tfdemo::GameEvent &event, std::vector<TimelineFact> &facts) const {
		const int victim = Client(event, "userid");
		const int attacker = Client(event, "attacker");
		if (victim == 0 || attacker == 0) {
			return;
		}
		if (attacker != victim) {
			facts.push_back(
			    MakeFact(TimelineFactKind::Damage, attacker, victim, ShortOf(event, "damageamount"), TeamOf(attacker)));
			return;
		}
		if (!sources_.jumps) {
			AddDerivedJump(victim, facts);
		}
	}

	// The rocket_jump or sticky_jump the game would have sent with a
	// player's damage to themselves: any of a soldier's, a demoman's only
	// when it left them blast jumping (most of a demoman's self damage is
	// from pipes, which the game does not announce).
	void AddDerivedJump(int victim, std::vector<TimelineFact> &facts) const {
		auto jumper = now_.players.find(victim);
		if (jumper == now_.players.end()) {
			return;
		}
		const TimelinePlayer &player = jumper->second;
		const bool announced = player.playerClass == kClassSoldier ||
		                       (player.playerClass == kClassDemoman && player.blastJumping);
		if (announced) {
			facts.push_back(MakeFact(TimelineFactKind::Jump, victim, 0, 0, player.team));
		}
	}

	// The medic_death the game would have sent with this player_death, when
	// the victim was a medic in the packet before (else now); charged by the
	// medigun of that moment.
	void AddDerivedMedicDeath(int victim, int attacker, std::vector<TimelineFact> &facts) const {
		const TimelinePlayer *medic = nullptr;
		if (before_ != nullptr && before_->players.count(victim) != 0) {
			medic = &before_->players.at(victim);
		} else if (now_.players.count(victim) != 0) {
			medic = &now_.players.at(victim);
		}
		if (medic == nullptr || medic->playerClass != kClassMedic) {
			return;
		}
		const int64_t charge = medic->uber >= kFullCharge ? 100 : 0;
		facts.push_back(MakeFact(TimelineFactKind::MedicDeath, attacker, victim, charge, medic->team));
	}

	const Roster &roster_;
	const EventSources &sources_;
	const TimelineMoment *before_;
	const TimelineMoment &now_;
};

// A capture start for every point whose capping team turned to a team.
void AddCaptureStarts(const TimelineObjective &before, const TimelineObjective &now,
                      std::vector<TimelineFact> &facts) {
	if (before.points.size() != now.points.size()) {
		return;
	}
	for (size_t index = 0; index < now.points.size(); ++index) {
		const TimelineControlPoint &point = now.points[index];
		if (point.cappingTeam == 0 || point.cappingTeam == before.points[index].cappingTeam) {
			continue;
		}
		const int64_t cappers =
		    point.cappingTeam >= 0 && point.cappingTeam < 4 ? point.playersOnPoint[point.cappingTeam] : 0;
		facts.push_back(AtPoint(MakeFact(TimelineFactKind::CapStart, 0, 0, cappers, point.cappingTeam),
		                        static_cast<int>(index)));
	}
}

// Text safe inside the plugin's JSON strings, which its reader ends at the
// next quote: quotes, backslashes and control characters (C0, DEL and the
// UTF-8 encoded C1) are dropped.
std::string JsonText(const std::string &text) {
	std::string safe;
	for (size_t index = 0; index < text.size(); ++index) {
		const auto byte = static_cast<unsigned char>(text[index]);
		if (byte == '"' || byte == '\\' || byte < 0x20 || byte == 0x7f) {
			continue;
		}
		const bool isC1 = byte == 0xc2 && index + 1 < text.size() &&
		                  static_cast<unsigned char>(text[index + 1]) >= 0x80 &&
		                  static_cast<unsigned char>(text[index + 1]) <= 0x9f;
		if (isC1) {
			++index;
			continue;
		}
		safe.push_back(text[index]);
	}
	return safe;
}

const char *BoolText(bool value) { return value ? "true" : "false"; }

std::string Format(const char *format, ...) LAB_PRINTF_FORMAT(1, 2);
std::string Format(const char *format, ...) {
	char buffer[512];
	va_list arguments;
	va_start(arguments, format);
	const int length = std::vsnprintf(buffer, sizeof(buffer), format, arguments);
	va_end(arguments);
	if (length < static_cast<int>(sizeof(buffer))) {
		return std::string(buffer, static_cast<size_t>(length));
	}
	std::string text(static_cast<size_t>(length) + 1, '\0');
	va_start(arguments, format);
	std::vsnprintf(text.data(), text.size(), format, arguments);
	va_end(arguments);
	text.pop_back();
	return text;
}

}  // namespace

const char *TimelineFactKindName(TimelineFactKind kind) {
	switch (kind) {
		case TimelineFactKind::Kill: return "kill";
		case TimelineFactKind::Damage: return "damage";
		case TimelineFactKind::UberDeploy: return "uber_deploy";
		case TimelineFactKind::MedicDeath: return "medic_death";
		case TimelineFactKind::CapStart: return "cap_start";
		case TimelineFactKind::CapBlocked: return "cap_blocked";
		case TimelineFactKind::Captured: return "captured";
		case TimelineFactKind::RoundStart: return "round_start";
		case TimelineFactKind::RoundActive: return "round_active";
		case TimelineFactKind::RoundWin: return "round_win";
		case TimelineFactKind::Jump: return "jump";
	}
	return "unknown";
}

void EventSources::Note(const tfdemo::GameEvent &event) {
	const std::string &name = event.name();
	chargeDeployed = chargeDeployed || name == "player_chargedeployed";
	medicDeath = medicDeath || name == "medic_death";
	startCapture = startCapture || name == "teamplay_point_startcapture";
	roundActive = roundActive || name == "teamplay_round_active";
	jumps = jumps || name == "rocket_jump" || name == "sticky_jump";
}

std::vector<TimelineFact> FactsFromEvents(const std::vector<tfdemo::GameEvent> &events, const Roster &roster,
                                          const EventSources &sources, const TimelineMoment *before,
                                          const TimelineMoment &now) {
	const PacketEvents packet(roster, sources, before, now);
	std::vector<TimelineFact> facts;
	for (const tfdemo::GameEvent &event : events) {
		packet.AddFactsOf(event, facts);
	}
	return facts;
}

std::vector<TimelineFact> FactsFromChanges(const EventSources &sources, const TimelineMoment *before,
                                           const TimelineMoment &now) {
	std::vector<TimelineFact> facts;
	if (before == nullptr) {
		return facts;
	}
	if (!sources.roundActive && !before->objective.roundActive && now.objective.roundActive) {
		facts.push_back(MakeFact(TimelineFactKind::RoundActive, 0, 0, 0, 0));
	}
	if (!sources.startCapture) {
		AddCaptureStarts(before->objective, now.objective, facts);
	}
	if (sources.chargeDeployed) {
		return facts;
	}
	for (const auto &[client, player] : now.players) {
		auto previous = before->players.find(client);
		if (previous != before->players.end() && !previous->second.releasing && player.releasing) {
			facts.push_back(MakeFact(TimelineFactKind::UberDeploy, client, player.healTarget, 0, player.team));
		}
	}
	return facts;
}

std::string RecordingLine(int tick, float tickInterval, const std::string &map, const std::string &file) {
	return Format("{\"type\":\"recording\",\"tick\":%d,\"delay\":0.0,\"tick_interval\":%.6f,\"map\":\"%s\","
	              "\"file\":\"%s\"}",
	              tick, static_cast<double>(tickInterval), JsonText(map).c_str(), JsonText(file).c_str());
}

std::string FactLine(int tick, const TimelineFact &fact) {
	std::string line = Format("{\"type\":\"fact\",\"tick\":%d,\"kind\":\"%s\",\"actor\":%d,\"affected\":%d,"
	                          "\"amount\":%" PRId64 ",\"point\":%d,\"team\":%" PRId64 ",\"custom\":%d",
	                          tick, TimelineFactKindName(fact.kind), fact.actor, fact.affected, fact.amount,
	                          fact.point, fact.team, fact.kill ? fact.kill->custom : 0);
	if (fact.kill) {
		line += fact.kill->crit ? ",\"crit\":1" : ",\"crit\":0";
	}
	line += '}';
	return line;
}

std::string SampleLine(int tick, const TimelinePlayer &player) {
	return Format("{\"type\":\"sample\",\"tick\":%d,\"client\":%d,\"origin\":[%.0f,%.0f,%.0f],\"health\":%" PRId64
	              ",\"team\":%" PRId64 ",\"class\":%" PRId64 ",\"alive\":%s,\"healers\":%" PRId64
	              ",\"uber\":%.2f,\"angles\":[%.1f,%.1f],\"ground\":%s}",
	              tick, player.client, static_cast<double>(player.origin[0]), static_cast<double>(player.origin[1]),
	              static_cast<double>(player.origin[2]), player.health, player.team, player.playerClass,
	              BoolText(player.alive), player.healers, static_cast<double>(player.uber),
	              static_cast<double>(player.angles[0]), static_cast<double>(player.angles[1]),
	              BoolText(player.onGround));
}

std::string ObjectiveLine(int tick, const TimelineObjective &objective) {
	std::string owners;
	std::string capping;
	for (size_t index = 0; index < kTimelineMaxControlPoints; ++index) {
		const bool known = index < objective.points.size();
		const char *separator = index == 0 ? "" : ",";
		owners += separator + std::to_string(known ? objective.points[index].owner : 0);
		capping += separator + std::to_string(known ? objective.points[index].cappingTeam : 0);
	}
	return Format("{\"type\":\"objective\",\"tick\":%d,\"contested\":%d,\"frontline\":%d,\"round_active\":%s,"
	              "\"owners\":[%s],\"capping\":[%s]}",
	              tick, objective.ContestedPoint(), objective.FrontlinePoint(), BoolText(objective.roundActive),
	              owners.c_str(), capping.c_str());
}

}  // namespace lab
