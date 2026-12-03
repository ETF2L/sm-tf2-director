// Copyright 2026 ETF2L Contributors, Dave
#include "lab/demo_bake.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <utility>

#include "director/math.h"
#include "director/rigs.h"
#include "lab/bake_entities.h"
#include "lab/error.h"
#include "tfdemo/demo.hpp"
#include "tfdemo/gameevent.hpp"
#include "tfdemo/messages.hpp"
#include "tfdemo/parser.hpp"
#include "tfdemo/prop.hpp"

namespace lab {

namespace {

// CGlobalVarsBase::nTimestampNetworkingBase and nTimestampRandomizeWindow
// (public/globalvars_base.h).
constexpr int kTimestampNetworkingBase = 100;
constexpr int kTimestampRandomizeWindow = 32;

// CGlobalVarsBase::GetNetworkBase.
int NetworkBase(int tick, int entity) {
	int entityMod = entity % kTimestampRandomizeWindow;
	return kTimestampNetworkingBase * ((tick - entityMod) / kTimestampNetworkingBase);
}

tfdemo::ParseOptions EntitiesOnly() {
	tfdemo::ParseOptions options;
	options.temp_entities = false;
	options.sounds = false;
	return options;
}

tfdemo::DemoFile DemoFileOf(const std::vector<uint8_t> &demo) {
	return tfdemo::DemoFile(tfdemo::Bytes::copy(demo.data(), demo.size()));
}

// Hears the scan's frames and entities.
class LayoutScanner : public tfdemo::DemoHandler {
public:
	void on_entity(const tfdemo::ParserState &, const tfdemo::Entity &entity, const tfdemo::EntityChange &) override {
		layout_.highestEntity = std::max(layout_.highestEntity, entity.index);
	}
	void on_message(const tfdemo::ParserState &, const tfdemo::Message &message, const tfdemo::MessageSpan &) override {
		const auto *entities = std::get_if<tfdemo::PacketEntitiesMessage>(&message);
		if (entities == nullptr) {
			return;
		}
		hasEntities_ = true;
		// The message may name every index below its max_entries, also in
		// the explicit deletions of server entities it never sent
		// (SV_WriteDeletions), which a client applies to a rig entity there.
		layout_.highestEntity = std::max(layout_.highestEntity, entities->max_entries - 1);
	}
	void on_packet(const tfdemo::ParserState &, const tfdemo::Packet &) override { hasEntities_ = false; }

	// After each frame.
	void FrameDone(const tfdemo::ParserState &state, const tfdemo::Packet *packet) {
		if (!hasEntities_ || packet == nullptr || packet->type != tfdemo::PacketType::Packet) {
			return;
		}
		layout_.frames.push_back({state.demo_tick(), state.server_tick()});
		if (layout_.modelIndex < 0) {
			const tfdemo::StringTable *models = state.string_tables().find("modelprecache");
			std::optional<int> index = models ? models->find(kRigModel) : std::nullopt;
			layout_.modelIndex = index.value_or(-1);
		}
	}

	DemoLayout layout_;

private:
	bool hasEntities_ = false;
};

// Remembers the frame the parser handles, for the step's caller.
class PacketSpy : public tfdemo::DemoHandler {
public:
	void on_packet(const tfdemo::ParserState &, const tfdemo::Packet &packet) override { packet_ = packet; }
	std::optional<tfdemo::Packet> packet_;
};

// mathlib's anglemod, as the splice and SendProxy_Angles apply it.
float AngleMod(float angle) {
	constexpr float kUnitsPerDegree = 65536.0f / 360.0f;
	return (360.0f / 65536.0f) * static_cast<float>(static_cast<int>(angle * kUnitsPerDegree) & 65535);
}

tfdemo::Vector ToVector(director::Vec3 value) { return {value.x, value.y, value.z}; }

// The value of a game event key from a number, as the key's type holds it.
tfdemo::GameEventValue EventValue(tfdemo::GameEventValueType type, double number) {
	switch (type) {
		case tfdemo::GameEventValueType::String: return std::string();
		case tfdemo::GameEventValueType::Float: return static_cast<float>(number);
		case tfdemo::GameEventValueType::Bool: return number != 0.0;
		default: break;
	}
	// A shot from a replay file may hold any number; an integer key takes
	// only those of its range.
	if (!(number > -2147483649.0 && number < 2147483648.0)) {
		throw LabError("a director event's integer key cannot hold " + std::to_string(number));
	}
	return static_cast<std::int32_t>(number);
}

// The fields of the event as SourceTV Manager fills them (cinema.inc's
// CreateBroadcastEvent).
std::map<std::string, double> EventFields(const director::Broadcast &broadcast) {
	if (broadcast.isFixed) {
		return {{"posx", director::RoundToZero(broadcast.position.x)},
		        {"posy", director::RoundToZero(broadcast.position.y)},
		        {"posz", director::RoundToZero(broadcast.position.z)},
		        {"theta", director::RoundToZero(broadcast.angles.x)},
		        {"phi", director::RoundToZero(broadcast.angles.y)},
		        {"target", broadcast.target},
		        {"fov", broadcast.fov}};
	}
	return {{"target1", broadcast.target1}, {"target2", broadcast.target2}, {"distance", broadcast.distance},
	        {"phi", broadcast.phi},         {"theta", broadcast.theta},     {"ineye", broadcast.inEye ? 1 : 0}};
}

}  // namespace

const char *EventNameOf(const director::Broadcast &broadcast) { return broadcast.isFixed ? "hltv_fixed" : "hltv_chase"; }

tfdemo::GameEvent DirectorEvent(const director::Broadcast &broadcast, const tfdemo::GameEventList &list) {
	const char *name = EventNameOf(broadcast);
	const tfdemo::GameEventDescriptor *descriptor = list.find(name);
	if (descriptor == nullptr) {
		throw LabError(std::string("the demo's game event list has no ") + name);
	}
	std::map<std::string, double> fields = EventFields(broadcast);
	tfdemo::GameEvent event;
	event.descriptor = descriptor;
	for (const tfdemo::GameEventKey &key : descriptor->keys) {
		auto field = fields.find(key.name);
		event.values.push_back(EventValue(key.type, field == fields.end() ? 0.0 : field->second));
		if (field != fields.end()) {
			fields.erase(field);
		}
	}
	if (!fields.empty()) {
		throw LabError(std::string("the demo's ") + name + " has no key " + fields.begin()->first);
	}
	return event;
}

int SimulationTimeValue(int simulationTick, int now, int entity) {
	int base = NetworkBase(now, entity);
	return simulationTick >= base ? (simulationTick - base) & 0xff : 0;
}

int SimulationTickOf(int value, int now, int entity) {
	int tick = NetworkBase(now, entity) + value;
	while (tick < now - 127) {
		tick += 256;
	}
	while (tick > now + 127) {
		tick -= 256;
	}
	return tick;
}

std::vector<uint8_t> ReadBinaryFile(const std::string &path) {
	std::ifstream file(path, std::ios::binary);
	if (!file) {
		throw LabError("cannot read " + path);
	}
	return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

void WriteBinaryFile(const std::string &path, const std::vector<uint8_t> &bytes) {
	std::ofstream file(path, std::ios::binary | std::ios::trunc);
	file.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
	if (!file) {
		throw LabError("cannot write " + path);
	}
}

DemoLayout ScanDemo(const std::vector<uint8_t> &demo) {
	tfdemo::DemoParser parser(DemoFileOf(demo), EntitiesOnly());
	LayoutScanner scanner;
	PacketSpy spy;
	tfdemo::HandlerList handlers;
	handlers.add(spy);
	handlers.add(scanner);
	for (bool more = true; more;) {
		spy.packet_.reset();
		more = parser.step(handlers);
		scanner.FrameDone(parser.state(), spy.packet_ ? &*spy.packet_ : nullptr);
	}
	return scanner.layout_;
}

std::map<int, RigEntities> AssignRigEntities(const std::vector<int> &rigs, int firstEntity) {
	std::map<int, RigEntities> entities;
	int next = firstEntity;
	for (int rig : rigs) {
		entities[rig] = {next, next + 1};
		next += 2;
	}
	return entities;
}

std::vector<PlacedEvent> PlaceEvents(const std::vector<CutEvent> &events, const std::vector<FrameTick> &frames) {
	std::vector<PlacedEvent> placed;
	for (const CutEvent &event : events) {
		placed.push_back({DemoTickOf(event.broadcastTick, frames), event.broadcast});
	}
	std::stable_sort(placed.begin(), placed.end(),
	                 [](const PlacedEvent &a, const PlacedEvent &b) { return a.demoTick < b.demoTick; });
	return placed;
}

namespace {

// The rig entities' state at one server tick: where each stands and its
// simulation tick (RigSimulationTime).
std::vector<RigEntityState> RigStatesAt(const BakePlan &plan, int serverTick, const PlayerClock &players) {
	std::vector<RigEntityState> states;
	for (const BakedRig &rig : plan.rigs) {
		RigPlacement placement = rig.track.At(serverTick);
		director::Vec3 lowered{0.0f, 0.0f, director::kRigViewHeight};
		director::Vec3 camera = placement.origin - lowered;
		director::Vec3 look = placement.look - lowered;
		float pitch = 0.0f, yaw = 0.0f;
		director::AnglesOf(look - camera, pitch, yaw);
		tfdemo::Vector angles{AngleMod(pitch), AngleMod(yaw), 0.0f};
		int subject = FollowSubjectAt(plan.follows, rig.rig, serverTick);
		int simulationTick = players.SimulationTick(subject).value_or(players.Newest().value_or(serverTick));
		int interpolationFrame = placement.teleports & 3;
		states.push_back({rig.entities.camera, ToVector(camera), angles, simulationTick, interpolationFrame});
		states.push_back({rig.entities.look, ToVector(look), angles, simulationTick, interpolationFrame});
	}
	std::sort(states.begin(), states.end(),
	          [](const RigEntityState &a, const RigEntityState &b) { return a.entity < b.entity; });
	return states;
}

// Hears the frames of the rewrite and keeps what the step's caller edits.
class BakeListener : public tfdemo::DemoHandler {
public:
	void on_packet(const tfdemo::ParserState &, const tfdemo::Packet &packet) override {
		packet_ = packet;
		spans_.clear();
		entities_.reset();
	}

	void on_message(const tfdemo::ParserState &state, const tfdemo::Message &message,
	                const tfdemo::MessageSpan &span) override {
		spans_.push_back(span);
		if (const auto *entities = std::get_if<tfdemo::PacketEntitiesMessage>(&message)) {
			entities_ = EntityMessage{spans_.size() - 1, *entities, FindEntityListEnd(*entities, state.entity_state())};
		}
	}

	struct EntityMessage {
		size_t number;
		tfdemo::PacketEntitiesMessage message;
		EntityListEnd end;
	};

	std::optional<tfdemo::Packet> packet_;
	std::vector<tfdemo::MessageSpan> spans_;
	std::optional<EntityMessage> entities_;
};

// The frame's message data with one message replaced.
tfdemo::BitStream ReplaceMessage(const tfdemo::BitStream &data, const std::vector<tfdemo::MessageSpan> &spans,
                                 size_t number, const tfdemo::Message &replacement, int protocol) {
	tfdemo::BitWriter out;
	for (size_t index = 0; index < spans.size(); ++index) {
		if (index == number) {
			tfdemo::write_message(out, replacement, protocol);
			continue;
		}
		tfdemo::BitStream message = data;
		message.seek(spans[index].begin);
		out.write_stream(message.read_substream(spans[index].end - spans[index].begin));
	}
	return out.stream();
}

// A packet frame of the events of one demo tick (rewrite.cpp's
// AppendEventFrame), with the packet's command info and sequence numbers.
std::vector<uint8_t> EventFrame(const tfdemo::MessagePacket &packet, int demoTick,
                                const std::vector<director::Broadcast> &broadcasts,
                                const tfdemo::ParserState &state) {
	tfdemo::BitWriter messages;
	for (const director::Broadcast &broadcast : broadcasts) {
		tfdemo::BitWriter event;
		tfdemo::write_game_event(event, DirectorEvent(broadcast, state.game_events()));
		tfdemo::write_message(messages, tfdemo::GameEventMessage{event.stream()}, state.protocol());
	}
	tfdemo::Packet frame;
	frame.type = tfdemo::PacketType::Packet;
	frame.tick = demoTick;
	tfdemo::MessagePacket body = packet;
	body.data = messages.stream();
	frame.body = std::move(body);
	tfdemo::BitWriter written;
	tfdemo::write_packet(written, frame);
	return written.take_bytes();
}

void StoreInt32(std::vector<uint8_t> &bytes, size_t offset, int32_t value) {
	auto raw = static_cast<uint32_t>(value);
	for (size_t i = 0; i < 4; ++i) {
		bytes[offset + i] = static_cast<uint8_t>(raw >> (8 * i));
	}
}

// demoheader_t: playback_frames and signonlength, the last two fields.
constexpr size_t kFrameCountOffset = tfdemo::kDemoHeaderSize - 8;
constexpr size_t kSignonLengthOffset = tfdemo::kDemoHeaderSize - 4;

void RequireFreeEntities(const BakePlan &plan, const DemoLayout &layout) {
	for (const BakedRig &rig : plan.rigs) {
		for (int entity : {rig.entities.camera, rig.entities.look}) {
			if (entity <= layout.highestEntity || entity >= tfdemo::kMaxEdicts) {
				throw LabError("rig " + std::to_string(rig.rig) + "'s entity " + std::to_string(entity) +
				               " is not above the demo's entities (up to " + std::to_string(layout.highestEntity) +
				               ") and below " + std::to_string(tfdemo::kMaxEdicts));
			}
		}
	}
}

}  // namespace

BakeResult BakeDemo(const std::vector<uint8_t> &demo, const BakePlan &plan, const DemoLayout &layout) {
	if (layout.modelIndex < 0) {
		throw LabError(std::string("the demo's modelprecache table has no ") + kRigModel);
	}
	RequireFreeEntities(plan, layout);
	std::vector<PlacedEvent> events = PlaceEvents(plan.events, layout.frames);
	auto nextEvent = events.begin();

	tfdemo::DemoFile file = DemoFileOf(demo);
	const tfdemo::DemoHeader header = file.header();
	tfdemo::DemoParser parser(std::move(file), EntitiesOnly());
	BakeListener listener;
	RigEntityWriter rigWriter(layout.modelIndex);
	PlayerClock players;

	BakeResult result;
	std::vector<uint8_t> &out = result.demo;
	out.reserve(demo.size() + demo.size() / 16);
	out.insert(out.end(), demo.begin(), demo.begin() + tfdemo::kDemoHeaderSize);
	size_t copied = tfdemo::kDemoHeaderSize;
	const size_t signonEnd = tfdemo::kDemoHeaderSize + static_cast<size_t>(std::max(header.signon_length, 0));
	int64_t signonGrowth = 0;
	bool afterSyncTick = false;
	std::optional<tfdemo::MessagePacket> lastPacket;

	for (bool more = true; more;) {
		const size_t frameBegin = parser.demo().offset();
		listener.packet_.reset();
		more = parser.step(listener);
		const size_t frameEnd = parser.demo().offset();
		if (!listener.packet_) {
			continue;
		}
		const tfdemo::Packet &packet = *listener.packet_;
		const tfdemo::ParserState &state = parser.state();

		// The events of the ticks before this frame's go in before it.
		bool takesEvents = afterSyncTick && lastPacket;
		bool isStop = packet.type == tfdemo::PacketType::Stop;
		std::vector<uint8_t> eventFrames;
		while (takesEvents && nextEvent != events.end() && (isStop || nextEvent->demoTick < packet.tick)) {
			int tick = nextEvent->demoTick;
			std::vector<director::Broadcast> ofTick;
			for (; nextEvent != events.end() && nextEvent->demoTick == tick; ++nextEvent) {
				ofTick.push_back(nextEvent->broadcast);
			}
			std::vector<uint8_t> frame = EventFrame(*lastPacket, tick, ofTick, state);
			eventFrames.insert(eventFrames.end(), frame.begin(), frame.end());
			result.framesInserted++;
			result.eventsInserted += static_cast<int>(ofTick.size());
		}
		if (!eventFrames.empty()) {
			out.insert(out.end(), demo.begin() + static_cast<std::ptrdiff_t>(copied),
			           demo.begin() + static_cast<std::ptrdiff_t>(frameBegin));
			out.insert(out.end(), eventFrames.begin(), eventFrames.end());
			copied = frameBegin;
		}

		if (packet.type == tfdemo::PacketType::SyncTick) {
			afterSyncTick = true;
		}
		if (packet.type == tfdemo::PacketType::Packet) {
			lastPacket = std::get<tfdemo::MessagePacket>(packet.body);
		}
		if (!listener.entities_) {
			continue;
		}

		// The rig entities into the frame's entity message.
		players.Update(state);
		const BakeListener::EntityMessage &entities = *listener.entities_;
		std::vector<RigEntityState> rigs = RigStatesAt(plan, state.server_tick(), players);
		RigEntries entries =
		    rigWriter.Entries(entities.message, entities.end.lastIndex, rigs, state.send_tables(), state.server_tick());
		if (entries.count == 0) {
			continue;
		}
		result.entityEntries += entries.count;
		tfdemo::PacketEntitiesMessage edited =
		    AppendEntityEntries(entities.message, entities.end, entries, rigs.back().entity);
		tfdemo::Packet frame = packet;
		auto &body = std::get<tfdemo::MessagePacket>(frame.body);
		body.data = ReplaceMessage(body.data, listener.spans_, entities.number, edited, state.protocol());
		tfdemo::BitWriter written;
		tfdemo::write_packet(written, frame);
		const std::vector<uint8_t> &bytes = written.bytes();
		out.insert(out.end(), demo.begin() + static_cast<std::ptrdiff_t>(copied),
		           demo.begin() + static_cast<std::ptrdiff_t>(frameBegin));
		out.insert(out.end(), bytes.begin(), bytes.end());
		copied = frameEnd;
		if (frameEnd <= signonEnd) {
			signonGrowth += static_cast<int64_t>(bytes.size()) - static_cast<int64_t>(frameEnd - frameBegin);
		}
		result.framesChanged++;
	}
	out.insert(out.end(), demo.begin() + static_cast<std::ptrdiff_t>(copied), demo.end());
	if (!parser.ended_with_stop()) {
		throw LabError("the demo has no stop frame");
	}
	if (nextEvent != events.end()) {
		throw LabError("the demo has no packet after its sync tick to put the events behind");
	}
	StoreInt32(out, kFrameCountOffset, header.playback_frames + result.framesInserted);
	StoreInt32(out, kSignonLengthOffset, static_cast<int32_t>(header.signon_length + signonGrowth));
	return result;
}

}  // namespace lab
