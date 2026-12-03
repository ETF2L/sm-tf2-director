// Copyright 2026 ETF2L Contributors, Dave
#include "lab/bake_entities.h"

#include <algorithm>
#include <string>

#include "lab/demo_bake.h"
#include "lab/error.h"
#include "tfdemo/prop.hpp"

namespace lab {

namespace {

// CL_ParseDeltaHeader's update kinds, low bit first: 00 delta, 01 enter
// (written as the value 2), 1x leave.
constexpr uint32_t kDeltaBits = 0;
constexpr uint32_t kEnterBits = 2;
constexpr int kRigSerial = 1;

// Entity flags and solid values of the public SDK (const.h, collision
// properties): what SpawnRigEntity's keyvalues give the entity.
constexpr int64_t kEffectNoShadow = 0x010;         // EF_NOSHADOW, "disableshadows"
constexpr int64_t kEffectNoReceiveShadow = 0x040;  // EF_NORECEIVESHADOW, "disablereceiveshadows"
constexpr int64_t kSolidNone = 0;                  // SOLID_NONE, "solid" "0"
constexpr int64_t kSolidFlagNotSolid = 0x0004;     // FSOLID_NOT_SOLID
constexpr int64_t kRenderTransColor = 1;           // kRenderTransColor, "rendermode" "1"
constexpr int64_t kWhiteTransparent = 0x00FFFFFF;  // color32 255 255 255 0, alpha in the top byte
constexpr int64_t kMoveTypePush = 7;               // MOVETYPE_PUSH of prop_dynamic
// The collision box of the rig model, as the demo's ammo packs have it.
constexpr tfdemo::Vector kRigModelMins{-9.48664856f, -9.50242138f, -0.26128f};
constexpr tfdemo::Vector kRigModelMaxs{9.48202419f, 9.49077034f, 14.9281359f};

const tfdemo::ServerClass &RigClass(const tfdemo::SendTableRegistry &classes) {
	const tfdemo::ServerClass *rigClass = classes.find_class(kRigClass);
	if (rigClass == nullptr) {
		throw LabError(std::string("the demo has no server class ") + kRigClass);
	}
	return *rigClass;
}

int PropIndex(const tfdemo::ServerClass &serverClass, const char *name) {
	std::optional<int> index = serverClass.find_prop(name);
	if (!index) {
		throw LabError(serverClass.name + " has no property " + name);
	}
	return *index;
}

// The properties of an entering rig entity: SpawnRigEntity's, by flat index.
std::map<int, tfdemo::PropValue> EnterProps(const tfdemo::ServerClass &rigClass, int modelIndex) {
	const auto handle = static_cast<int64_t>(tfdemo::kInvalidEntityHandle);
	const std::pair<const char *, tfdemo::PropValue> values[] = {
	    {"m_nModelIndex", static_cast<int64_t>(modelIndex)},
	    {"m_nRenderMode", kRenderTransColor},
	    {"m_clrRender", kWhiteTransparent},
	    {"m_nRenderFX", int64_t{0}},
	    {"m_fEffects", kEffectNoShadow | kEffectNoReceiveShadow},
	    {"m_nSolidType", kSolidNone},
	    {"m_usSolidFlags", kSolidFlagNotSolid},
	    {"m_CollisionGroup", int64_t{0}},
	    {"m_nSurroundType", int64_t{0}},
	    {"m_vecMins", kRigModelMins},
	    {"m_vecMaxs", kRigModelMaxs},
	    {"m_vecMinsPreScaled", kRigModelMins},
	    {"m_vecMaxsPreScaled", kRigModelMaxs},
	    {"m_iTeamNum", int64_t{0}},
	    {"moveparent", handle},
	    {"m_iParentAttachment", int64_t{0}},
	    {"m_hOwnerEntity", handle},
	    {"m_hEffectEntity", handle},
	    {"m_hLightingOrigin", handle},
	    {"m_hLightingOriginRelative", handle},
	    {"movetype", kMoveTypePush},
	    {"m_flModelScale", 1.0f},
	    {"m_nSkin", int64_t{0}},
	    {"m_nBody", int64_t{0}},
	    {"m_nSequence", int64_t{0}},
	    {"m_flCycle", 0.0f},
	    {"m_fadeMinDist", -1.0f},
	    {"m_fadeMaxDist", 0.0f},
	    {"m_flFadeScale", 1.0f},
	};
	std::map<int, tfdemo::PropValue> props;
	for (const auto &[name, value] : values) {
		props[PropIndex(rigClass, name)] = value;
	}
	return props;
}

std::vector<tfdemo::ChangedProp> AsChangedProps(const std::map<int, tfdemo::PropValue> &props) {
	std::vector<tfdemo::ChangedProp> changed;
	for (const auto &[index, value] : props) {
		changed.push_back({index, value});
	}
	return changed;
}

}  // namespace

EntityListEnd FindEntityListEnd(const tfdemo::PacketEntitiesMessage &message, const tfdemo::EntityState &before) {
	const tfdemo::SendTableRegistry &classes = *before.classes();
	tfdemo::BitStream data = message.data;
	data.seek(0);
	std::vector<tfdemo::ChangedProp> props;
	int index = -1;
	for (int entry = 0; entry < message.updated_entries; ++entry) {
		index += 1 + static_cast<int>(data.read_ubit_var());
		bool leaves = data.read_bool();
		bool second = data.read_bool();
		const tfdemo::ServerClass *serverClass = nullptr;
		if (!leaves && second) {
			serverClass = &classes.server_class(static_cast<int>(data.read_bits(classes.class_bits())));
			data.read_bits(tfdemo::kEntitySerialBits);
		} else if (!leaves) {
			const tfdemo::Entity *entity = before.entity(index);
			if (entity == nullptr) {
				throw LabError("an entity message updates entity " + std::to_string(index) + ", which does not exist");
			}
			serverClass = entity->server_class;
		}
		if (serverClass != nullptr) {
			props.clear();
			tfdemo::decode_props(data, *serverClass, props);
		}
	}
	return {data.position(), index};
}

RigEntries RigEntityWriter::Entries(const tfdemo::PacketEntitiesMessage &message, int afterIndex,
                                    const std::vector<RigEntityState> &states,
                                    const tfdemo::SendTableRegistry &classes, int serverTick) {
	if (!message.delta_from) {
		sent_.clear();  // a full update deletes every entity first
	}
	const tfdemo::ServerClass &rigClass = RigClass(classes);
	const int origin = PropIndex(rigClass, "m_vecOrigin");
	const int angles = PropIndex(rigClass, "m_angRotation");
	const int simulationTime = PropIndex(rigClass, "m_flSimulationTime");
	const int interpolationFrame = PropIndex(rigClass, "m_ubInterpolationFrame");

	RigEntries entries;
	int lastIndex = afterIndex;
	for (const RigEntityState &state : states) {
		if (state.entity <= lastIndex) {
			throw LabError("rig entity " + std::to_string(state.entity) + " would follow entity " +
			               std::to_string(lastIndex) + " in an entity message");
		}
		Sent now{state.origin, state.angles, SimulationTimeValue(state.simulationTick, serverTick, state.entity),
		         state.interpolationFrame};
		auto sent = sent_.find(state.entity);
		bool enters = sent == sent_.end();
		std::map<int, tfdemo::PropValue> props;
		if (enters) {
			props = EnterProps(rigClass, modelIndex_);
		}
		bool moved = enters || sent->second.origin != now.origin || sent->second.angles != now.angles ||
		             sent->second.interpolationFrame != now.interpolationFrame;
		if (!moved) {
			continue;
		}
		props[origin] = now.origin;
		props[angles] = now.angles;
		props[interpolationFrame] = static_cast<int64_t>(now.interpolationFrame);
		if (enters || sent->second.simulationValue != now.simulationValue) {
			props[simulationTime] = static_cast<int64_t>(now.simulationValue);
		}

		// SV_WriteDeltaHeader: the index step from the entry before.
		entries.bits.write_ubit_var(static_cast<uint32_t>(state.entity - lastIndex - 1));
		entries.bits.write_bits(enters ? kEnterBits : kDeltaBits, 2);
		if (enters) {
			entries.bits.write_checked_bits(rigClass.id, classes.class_bits(), "rig class id");
			entries.bits.write_checked_bits(kRigSerial, tfdemo::kEntitySerialBits, "rig serial");
		}
		tfdemo::encode_props(entries.bits, rigClass, AsChangedProps(props));
		lastIndex = state.entity;
		sent_[state.entity] = now;
		entries.count++;
	}
	return entries;
}

tfdemo::PacketEntitiesMessage AppendEntityEntries(const tfdemo::PacketEntitiesMessage &message,
                                                  const EntityListEnd &end, const RigEntries &entries,
                                                  int highestEntity) {
	int count = message.updated_entries + entries.count;
	if (count > tfdemo::kMaxPacketEntitiesMaxEntries) {
		throw LabError("an entity message would have " + std::to_string(count) + " entries");
	}
	tfdemo::BitStream data = message.data;
	data.seek(0);
	tfdemo::BitWriter out;
	out.write_stream(data.read_substream(end.bit));
	out.write_stream(entries.bits.stream());
	out.write_stream(data);
	tfdemo::PacketEntitiesMessage edited = message;
	edited.updated_entries = count;
	edited.max_entries = std::max(message.max_entries, highestEntity + 1);
	edited.data = out.stream();
	return edited;
}

void PlayerClock::Update(const tfdemo::ParserState &state) {
	const int maxClients = state.server_info() ? state.server_info()->max_clients : 0;
	const int now = state.server_tick();
	for (int player = 1; player <= maxClients; ++player) {
		const tfdemo::Entity *entity = state.entity(player);
		const tfdemo::PropValue *value = entity ? entity->find("m_flSimulationTime") : nullptr;
		if (value == nullptr || !value->is_int()) {
			players_.erase(player);
			continue;
		}
		Clock &clock = players_[player];
		clock.inPvs = entity->in_pvs;
		int raw = static_cast<int>(value->as_int());
		if (raw != clock.value) {
			clock.value = raw;
			clock.tick = SimulationTickOf(raw, now, player);
		}
	}
}

std::optional<int> PlayerClock::SimulationTick(int player) const {
	auto found = players_.find(player);
	if (found == players_.end()) {
		return std::nullopt;
	}
	return found->second.tick;
}

std::optional<int> PlayerClock::Newest() const {
	std::optional<int> newest;
	for (const auto &[player, clock] : players_) {
		if (clock.inPvs && (!newest || clock.tick > *newest)) {
			newest = clock.tick;
		}
	}
	return newest;
}

}  // namespace lab
