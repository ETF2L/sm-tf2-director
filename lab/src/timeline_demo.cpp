// Copyright 2026 ETF2L Contributors, Dave
//
// ReadTimelinePackets: the demo's packet frames with the roster and the state
// at their ends.
#include "lab/timeline_demo.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string_view>
#include <unordered_map>

#include "lab/error.h"
#include "tfdemo/error.hpp"

namespace lab {

namespace {

// The client name SourceTV writes into the header of every demo it records.
constexpr std::string_view kSourceTvRecorder = "SourceTV Demo";
constexpr std::string_view kUserinfoTable = "userinfo";

constexpr std::string_view kClassPlayer = "CTFPlayer";
constexpr std::string_view kClassMedigun = "CWeaponMedigun";
constexpr std::string_view kClassObjectiveResource = "CTFObjectiveResource";
constexpr std::string_view kClassGameRules = "CTFGameRulesProxy";

constexpr int64_t kTeamRed = 2;
constexpr int64_t kTeamBlu = 3;
// m_iRoundState while a round is being played (RoundState_RoundRunning).
constexpr int64_t kRoundStateRunning = 4;
constexpr int64_t kLifeStateAlive = 0;
// FL_ONGROUND in m_fFlags.
constexpr int64_t kFlagOnGround = 1;
// TFCond_BlastJumping (81) is bit 17 of m_nPlayerCondEx2, conditions 64 to 95.
constexpr int64_t kCondEx2BlastJumping = int64_t{1} << (81 - 64);
// Entity handles keep the entity index in their low 11 bits; all ones is an
// empty handle.
constexpr int64_t kHandleIndexMask = 0x7ff;

using PropIndex = std::optional<int>;

// The send props this tool reads of each class, looked up once per class.
struct PlayerProps {
	PropIndex team, playerClass, originXY, originZ, eyePitch, eyeYaw, lifeState, health, flags, numHealers, condEx2;
};
struct MedigunProps {
	PropIndex owner, chargeLevel, chargeRelease, healingTarget;
};
struct ObjectiveProps {
	PropIndex numControlPoints;
	PropIndex owner[kTimelineMaxControlPoints], cappingTeam[kTimelineMaxControlPoints],
	    teamInZone[kTimelineMaxControlPoints], locked[kTimelineMaxControlPoints];
	PropIndex membersOnPoint[kTimelineMaxControlPoints * 4];
};

PropIndex ArrayElement(const tfdemo::ServerClass &serverClass, const char *array, int element) {
	// Room for "%03d" of any int: a sign, ten digits and the NUL.
	char name[12];
	std::snprintf(name, sizeof(name), "%03d", element);
	return serverClass.find_prop(array, name);
}

PlayerProps PlayerPropsOf(const tfdemo::ServerClass &c) {
	return {c.find_prop("DT_BaseEntity", "m_iTeamNum"),
	        c.find_prop("DT_TFPlayerClassShared", "m_iClass"),
	        c.find_prop("DT_TFNonLocalPlayerExclusive", "m_vecOrigin"),
	        c.find_prop("DT_TFNonLocalPlayerExclusive", "m_vecOrigin[2]"),
	        c.find_prop("DT_TFNonLocalPlayerExclusive", "m_angEyeAngles[0]"),
	        c.find_prop("DT_TFNonLocalPlayerExclusive", "m_angEyeAngles[1]"),
	        c.find_prop("DT_BasePlayer", "m_lifeState"),
	        c.find_prop("DT_BasePlayer", "m_iHealth"),
	        c.find_prop("DT_BasePlayer", "m_fFlags"),
	        c.find_prop("DT_TFPlayerShared", "m_nNumHealers"),
	        c.find_prop("DT_TFPlayerShared", "m_nPlayerCondEx2")};
}

MedigunProps MedigunPropsOf(const tfdemo::ServerClass &c) {
	return {c.find_prop("DT_BaseCombatWeapon", "m_hOwner"),
	        c.find_prop("DT_TFWeaponMedigunDataNonLocal", "m_flChargeLevel"),
	        c.find_prop("DT_WeaponMedigun", "m_bChargeRelease"), c.find_prop("DT_WeaponMedigun", "m_hHealingTarget")};
}

// The per-point arrays come as one prop per element named "000", "001"...;
// m_iNumTeamMembers holds the points of team 0, then of team 1 and so on.
ObjectiveProps ObjectivePropsOf(const tfdemo::ServerClass &c) {
	ObjectiveProps props;
	props.numControlPoints = c.find_prop("DT_BaseTeamObjectiveResource", "m_iNumControlPoints");
	for (int point = 0; point < kTimelineMaxControlPoints; ++point) {
		props.owner[point] = ArrayElement(c, "m_iOwner", point);
		props.cappingTeam[point] = ArrayElement(c, "m_iCappingTeam", point);
		props.teamInZone[point] = ArrayElement(c, "m_iTeamInZone", point);
		props.locked[point] = ArrayElement(c, "m_bCPLocked", point);
	}
	for (int element = 0; element < kTimelineMaxControlPoints * 4; ++element) {
		props.membersOnPoint[element] = ArrayElement(c, "m_iNumTeamMembers", element);
	}
	return props;
}

std::optional<int64_t> IntegerOf(const tfdemo::Entity &entity, PropIndex index) {
	if (!index || !entity.props[static_cast<size_t>(*index)].is_int()) {
		return std::nullopt;
	}
	return entity.props[static_cast<size_t>(*index)].as_int();
}

std::optional<float> FloatOf(const tfdemo::Entity &entity, PropIndex index) {
	if (!index || !entity.props[static_cast<size_t>(*index)].is_float()) {
		return std::nullopt;
	}
	return entity.props[static_cast<size_t>(*index)].as_float();
}

// The entity index a handle points at; none for an empty handle.
std::optional<int> HandleIndex(int64_t handle) {
	const int64_t index = handle & kHandleIndexMask;
	if (index == kHandleIndexMask) {
		return std::nullopt;
	}
	return static_cast<int>(index);
}

// An angle in -180 to 180 degrees, as the server's eye angles are; the demo
// sends them in 0 to 360. Rust's rem_euclid, as the Rust tool computed it.
float SignedDegrees(float degrees) {
	float wrapped = std::fmod(degrees, 360.0f);
	if (wrapped < 0.0f) {
		wrapped += 360.0f;
	}
	return wrapped > 180.0f ? wrapped - 360.0f : wrapped;
}

bool IsOfClass(const tfdemo::Entity &entity, std::string_view name) {
	return entity.in_pvs && entity.server_class != nullptr && entity.server_class->name == name;
}

// The first entity of a server class, for the singletons such as the game
// rules; nullptr when none is there.
const tfdemo::Entity *FirstOfClass(const std::vector<const tfdemo::Entity *> &entities, std::string_view name) {
	auto found = std::find_if(entities.begin(), entities.end(),
	                          [name](const tfdemo::Entity *entity) { return IsOfClass(*entity, name); });
	return found == entities.end() ? nullptr : *found;
}

// The demo's state read into moments, with the prop indices of each class
// looked up once.
class MomentReader {
public:
	TimelineMoment Read(const tfdemo::ParserState &state, const Roster &roster) {
		TimelineMoment moment;
		std::vector<const tfdemo::Entity *> entities = state.entities();
		std::unordered_map<int, const tfdemo::Entity *> mediguns = MedigunsByOwner(entities);
		for (int client = 1; client <= kTimelineMaxClients; ++client) {
			const tfdemo::Entity *entity = state.entity(client);
			if (entity == nullptr || !IsOfClass(*entity, kClassPlayer) || !roster.IsClient(client)) {
				continue;
			}
			auto medigun = mediguns.find(client);
			std::optional<TimelinePlayer> player =
			    ReadPlayer(client, *entity, medigun == mediguns.end() ? nullptr : medigun->second);
			if (player) {
				moment.players.emplace(client, *player);
			}
		}
		moment.objective = ReadObjective(entities);
		return moment;
	}

	// New server classes: every cached prop index is of the old ones.
	void Forget() {
		players_.clear();
		mediguns_.clear();
		objectives_.clear();
	}

private:
	template <typename Props, typename Lookup>
	static const Props &Cached(std::unordered_map<const tfdemo::ServerClass *, Props> &cache,
	                           const tfdemo::ServerClass &serverClass, Lookup lookup) {
		auto found = cache.find(&serverClass);
		if (found == cache.end()) {
			found = cache.emplace(&serverClass, lookup(serverClass)).first;
		}
		return found->second;
	}

	// The medigun of each owner; of two, the one at the higher index.
	std::unordered_map<int, const tfdemo::Entity *> MedigunsByOwner(const std::vector<const tfdemo::Entity *> &entities) {
		std::unordered_map<int, const tfdemo::Entity *> byOwner;
		for (const tfdemo::Entity *entity : entities) {
			if (!IsOfClass(*entity, kClassMedigun)) {
				continue;
			}
			const MedigunProps &props = Cached(mediguns_, *entity->server_class, MedigunPropsOf);
			std::optional<int64_t> ownerHandle = IntegerOf(*entity, props.owner);
			std::optional<int> owner = ownerHandle ? HandleIndex(*ownerHandle) : std::nullopt;
			if (owner) {
				byOwner[*owner] = entity;
			}
		}
		return byOwner;
	}

	// A player on RED or BLU; none for spectators and unassigned players.
	std::optional<TimelinePlayer> ReadPlayer(int client, const tfdemo::Entity &entity, const tfdemo::Entity *medigun) {
		const PlayerProps &props = Cached(players_, *entity.server_class, PlayerPropsOf);
		std::optional<int64_t> team = IntegerOf(entity, props.team);
		if (!team || (*team != kTeamRed && *team != kTeamBlu)) {
			return std::nullopt;
		}

		TimelinePlayer player;
		player.client = client;
		player.team = *team;
		player.playerClass = IntegerOf(entity, props.playerClass).value_or(0);
		if (props.originXY && entity.props[static_cast<size_t>(*props.originXY)].is_vector_xy()) {
			tfdemo::VectorXY xy = entity.props[static_cast<size_t>(*props.originXY)].as_vector_xy();
			player.origin[0] = xy.x;
			player.origin[1] = xy.y;
		}
		player.origin[2] = FloatOf(entity, props.originZ).value_or(0.0f);
		player.alive = IntegerOf(entity, props.lifeState) == kLifeStateAlive;
		player.health = IntegerOf(entity, props.health).value_or(0);
		player.angles[0] = SignedDegrees(FloatOf(entity, props.eyePitch).value_or(0.0f));
		player.angles[1] = SignedDegrees(FloatOf(entity, props.eyeYaw).value_or(0.0f));
		player.onGround = (IntegerOf(entity, props.flags).value_or(0) & kFlagOnGround) != 0;
		player.healers = IntegerOf(entity, props.numHealers).value_or(0);
		player.blastJumping = player.alive && (IntegerOf(entity, props.condEx2).value_or(0) & kCondEx2BlastJumping) != 0;
		if (medigun == nullptr || player.playerClass != kClassMedic) {
			return player;
		}

		const MedigunProps &gun = Cached(mediguns_, *medigun->server_class, MedigunPropsOf);
		player.uber = FloatOf(*medigun, gun.chargeLevel).value_or(0.0f);
		player.releasing = player.alive && IntegerOf(*medigun, gun.chargeRelease) == 1;
		std::optional<int64_t> targetHandle = IntegerOf(*medigun, gun.healingTarget);
		std::optional<int> target = targetHandle ? HandleIndex(*targetHandle) : std::nullopt;
		if (target && *target >= 1 && *target <= kTimelineMaxClients) {
			player.healTarget = *target;
		}
		return player;
	}

	// No points before the resource has entered or on maps without points.
	TimelineObjective ReadObjective(const std::vector<const tfdemo::Entity *> &entities) {
		TimelineObjective objective;
		const tfdemo::Entity *rules = FirstOfClass(entities, kClassGameRules);
		if (rules != nullptr) {
			PropIndex roundState = rules->server_class->find_prop("DT_TeamplayRoundBasedRules", "m_iRoundState");
			objective.roundActive = IntegerOf(*rules, roundState) == kRoundStateRunning;
		}
		const tfdemo::Entity *resource = FirstOfClass(entities, kClassObjectiveResource);
		if (resource == nullptr) {
			return objective;
		}

		const ObjectiveProps &props = Cached(objectives_, *resource->server_class, ObjectivePropsOf);
		const int64_t count =
		    std::clamp<int64_t>(IntegerOf(*resource, props.numControlPoints).value_or(0), 0, kTimelineMaxControlPoints);
		for (int point = 0; point < count; ++point) {
			TimelineControlPoint controlPoint;
			controlPoint.owner = IntegerOf(*resource, props.owner[point]).value_or(0);
			controlPoint.cappingTeam = IntegerOf(*resource, props.cappingTeam[point]).value_or(0);
			controlPoint.teamInZone = IntegerOf(*resource, props.teamInZone[point]).value_or(0);
			controlPoint.locked = IntegerOf(*resource, props.locked[point]).value_or(0) != 0;
			for (int team = 0; team < 4; ++team) {
				controlPoint.playersOnPoint[team] =
				    IntegerOf(*resource, props.membersOnPoint[point + team * kTimelineMaxControlPoints]).value_or(0);
			}
			objective.points.push_back(controlPoint);
		}
		return objective;
	}

	std::unordered_map<const tfdemo::ServerClass *, PlayerProps> players_;
	std::unordered_map<const tfdemo::ServerClass *, MedigunProps> mediguns_;
	std::unordered_map<const tfdemo::ServerClass *, ObjectiveProps> objectives_;
};

// What one packet frame brought: its game events and its tick, with the
// roster kept up to date across frames.
class PacketCollector : public tfdemo::DemoHandler {
public:
	explicit PacketCollector(MomentReader &moments) : moments_(moments) {}

	void on_packet(const tfdemo::ParserState &, const tfdemo::Packet &packet) override {
		frameType_ = packet.type;
		events_.clear();
	}
	void on_message(const tfdemo::ParserState &, const tfdemo::Message &message, const tfdemo::MessageSpan &) override {
		const auto *netTick = std::get_if<tfdemo::NetTickMessage>(&message);
		if (netTick != nullptr && IsPacketFrame()) {
			tick_ = static_cast<int>(netTick->tick);
		}
	}
	void on_game_event(const tfdemo::ParserState &, const tfdemo::GameEvent &event) override {
		if (IsPacketFrame()) {
			events_.push_back(event);
		}
	}
	void on_string_table_changed(const tfdemo::ParserState &, const tfdemo::StringTable &table,
	                             const tfdemo::StringTableChange &change) override {
		if (table.name() == kUserinfoTable) {
			roster_.Update(table, change.index);
		}
	}
	void on_data_tables(const tfdemo::ParserState &) override { moments_.Forget(); }

	bool IsPacketFrame() const { return frameType_ == tfdemo::PacketType::Packet; }
	int Tick() const { return tick_; }
	const std::vector<tfdemo::GameEvent> &Events() const { return events_; }
	const Roster &Players() const { return roster_; }

private:
	MomentReader &moments_;
	tfdemo::PacketType frameType_ = tfdemo::PacketType::Stop;
	int tick_ = 0;
	std::vector<tfdemo::GameEvent> events_;
	Roster roster_;
};

// The entity index a userinfo entry's text names plus one, as the Rust
// tool's parser read it: the text as an unsigned number, else none.
std::optional<int> ClientOfEntryText(const std::string &text) {
	if (text.empty() || text.size() > 9 || !std::all_of(text.begin(), text.end(), [](char c) {
		    return c >= '0' && c <= '9';
	    })) {
		return std::nullopt;
	}
	return std::stoi(text) + 1;
}

}  // namespace

int TimelineObjective::ContestedPoint() const {
	for (size_t index = 0; index < points.size(); ++index) {
		if (points[index].cappingTeam != 0) {
			return static_cast<int>(index);
		}
	}
	for (size_t index = 0; index < points.size(); ++index) {
		if (points[index].teamInZone != 0 && points[index].teamInZone != points[index].owner) {
			return static_cast<int>(index);
		}
	}
	return FrontlinePoint();
}

int TimelineObjective::FrontlinePoint() const {
	if (points.empty()) {
		return kTimelineNoPoint;
	}
	for (size_t index = 1; index < points.size(); ++index) {
		if (points[index].owner == points[0].owner) {
			continue;
		}
		return points[index].locked ? static_cast<int>(index) - 1 : static_cast<int>(index);
	}
	return static_cast<int>(points.size()) - 1;
}

int64_t TimelineMoment::TeamOf(int client) const {
	auto player = players.find(client);
	return player == players.end() ? 0 : player->second.team;
}

// An entry is a player when it has player_info_t with a SteamID and is not
// SourceTV; a short or empty entry frees the slot of its index.
void Roster::Update(const tfdemo::StringTable &userinfo, int index) {
	const tfdemo::StringTableEntry &entry = userinfo.entry(index);
	std::optional<tfdemo::PlayerInfo> info;
	try {
		info = tfdemo::read_player_info(userinfo, index);
	} catch (const tfdemo::ParseError &) {
		info.reset();
	}
	std::optional<int> client = ClientOfEntryText(entry.text);
	if (!info || !client || info->guid.empty() || info->is_hltv) {
		Remove(index + 1);
		return;
	}
	Insert({*client, static_cast<uint16_t>(info->user_id), info->name});
}

void Roster::Insert(const RosterPlayer &player) {
	Remove(player.client);
	clientOfUser_[player.userId] = player.client;
	seen_[player.userId] = player;
	byClient_[player.client] = player;
}

void Roster::Remove(int client) {
	auto player = byClient_.find(client);
	if (player == byClient_.end()) {
		return;
	}
	clientOfUser_.erase(player->second.userId);
	byClient_.erase(player);
}

int Roster::ClientOfUser(uint16_t userId) const {
	auto client = clientOfUser_.find(userId);
	return client == clientOfUser_.end() ? 0 : client->second;
}

std::vector<RosterPlayer> Roster::Seen() const {
	std::vector<RosterPlayer> players;
	for (const auto &[userId, player] : seen_) {
		players.push_back(player);
	}
	std::sort(players.begin(), players.end(), [](const RosterPlayer &a, const RosterPlayer &b) {
		return a.client != b.client ? a.client < b.client : a.userId < b.userId;
	});
	return players;
}

void ReadTimelinePackets(const tfdemo::Bytes &demo, bool withEntities,
                         const std::function<bool(const TimelinePacket &)> &onPacket) {
	tfdemo::ParseOptions options;
	options.entities = withEntities;
	options.temp_entities = false;
	options.sounds = false;
	tfdemo::DemoParser parser(tfdemo::DemoFile(demo), options);
	const tfdemo::DemoHeader &header = parser.demo().header();
	if (header.client_name != kSourceTvRecorder) {
		throw LabError("not a SourceTV demo: recorded by \"" + header.client_name +
		               "\", which sees only its own player");
	}

	MomentReader moments;
	PacketCollector collector(moments);
	while (parser.step(collector)) {
		if (!collector.IsPacketFrame() || collector.Tick() == 0) {
			continue;
		}
		const TimelineMoment moment = withEntities ? moments.Read(parser.state(), collector.Players())
		                                           : TimelineMoment{};
		const TimelinePacket packet{header.map_name,     collector.Tick(),       parser.state().tick_interval(),
		                            collector.Events(), collector.Players(), moment};
		if (!onPacket(packet)) {
			return;
		}
	}
}

}  // namespace lab
