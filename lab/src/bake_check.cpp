// Copyright 2026 ETF2L Contributors, Dave
//
// CheckBakedDemo: the original and the baked demo parsed side by side.
#include <cmath>
#include <set>
#include <string>
#include <utility>

#include "director/rigs.h"
#include "lab/bake_entities.h"
#include "lab/demo_bake.h"
#include "lab/error.h"
#include "tfdemo/parser.hpp"

namespace lab {

namespace {

// The coordinate encoding keeps 1/32 of a unit (bit coords); a little more
// for the float sums of the interpolation.
constexpr double kOriginTolerance = 0.07;

struct ChangeRecord {
	int index = 0;
	tfdemo::EntityChange::Kind kind = tfdemo::EntityChange::Kind::Updated;
	std::vector<std::pair<int, tfdemo::PropValue>> props;

	bool operator==(const ChangeRecord &other) const {
		return index == other.index && kind == other.kind && props == other.props;
	}
};

struct EventRecord {
	std::string name;
	std::vector<tfdemo::GameEventValue> values;

	bool operator==(const EventRecord &other) const { return name == other.name && values == other.values; }
};

bool IsDirectorEvent(const std::string &name) { return name == "hltv_chase" || name == "hltv_fixed"; }

// What one frame of a parse did, the rig entities left out.
class FrameRecorder : public tfdemo::DemoHandler {
public:
	explicit FrameRecorder(std::set<int> rigEntities) : rigEntities_(std::move(rigEntities)) {}

	void on_packet(const tfdemo::ParserState &, const tfdemo::Packet &packet) override {
		packet_ = packet;
		changes_.clear();
		events_.clear();
		messages_ = 0;
		gameEventMessages_ = 0;
		hasEntities_ = false;
	}
	void on_message(const tfdemo::ParserState &, const tfdemo::Message &message, const tfdemo::MessageSpan &) override {
		// The padding of a frame the bake wrote may read as a Nop.
		messages_ += std::holds_alternative<tfdemo::NopMessage>(message) ? 0 : 1;
		gameEventMessages_ += std::holds_alternative<tfdemo::GameEventMessage>(message) ? 1 : 0;
		hasEntities_ = hasEntities_ || std::holds_alternative<tfdemo::PacketEntitiesMessage>(message);
	}
	void on_game_event(const tfdemo::ParserState &, const tfdemo::GameEvent &event) override {
		events_.push_back({event.name(), event.values});
	}
	void on_entity(const tfdemo::ParserState &, const tfdemo::Entity &entity,
	               const tfdemo::EntityChange &change) override {
		if (rigEntities_.count(entity.index) != 0) {
			return;
		}
		ChangeRecord record{entity.index, change.kind, {}};
		for (int prop : change.changed_props) {
			record.props.emplace_back(prop, entity.props[static_cast<size_t>(prop)]);
		}
		changes_.push_back(std::move(record));
	}

	// A frame of director events only, as the bake puts them in. A demo
	// recorded with a director running has such frames of its own.
	bool IsDirectorEventFrame() const {
		if (!packet_ || packet_->type != tfdemo::PacketType::Packet || messages_ == 0 ||
		    messages_ != gameEventMessages_) {
			return false;
		}
		for (const EventRecord &event : events_) {
			if (!IsDirectorEvent(event.name)) {
				return false;
			}
		}
		return true;
	}

	// The same frame as the other parse's: kind, demo tick, entity changes
	// and game events.
	bool IsSameFrameAs(const FrameRecorder &other) const {
		return packet_ && other.packet_ && packet_->type == other.packet_->type &&
		       packet_->tick == other.packet_->tick && changes_ == other.changes_ && events_ == other.events_;
	}

	// A frame the bake put in before the original's frame `original` holds,
	// the next one to compare. The bake puts its frames behind every frame
	// of the original at their demo tick, so a director event frame the
	// original has as well is the original's own.
	bool IsInsertedBefore(const FrameRecorder &original) const {
		return IsDirectorEventFrame() && !IsSameFrameAs(original);
	}

	std::optional<tfdemo::Packet> packet_;
	std::vector<ChangeRecord> changes_;
	std::vector<EventRecord> events_;
	bool hasEntities_ = false;

private:
	std::set<int> rigEntities_;
	int messages_ = 0;
	int gameEventMessages_ = 0;
};

std::string FrameName(const tfdemo::Packet &packet) {
	return std::string(tfdemo::to_string(packet.type)) + " frame at demo tick " + std::to_string(packet.tick);
}

double Distance(const tfdemo::Vector &a, const tfdemo::Vector &b) {
	double dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
	return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// The rig entities of the frame against the plan; the largest origin error.
double CheckRigEntities(const tfdemo::ParserState &state, const BakePlan &plan, const DemoLayout &layout,
                        int &samples) {
	double worst = 0.0;
	const int tick = state.server_tick();
	for (const BakedRig &rig : plan.rigs) {
		RigPlacement placement = rig.track.At(tick);
		const std::pair<int, director::Vec3> expected[] = {{rig.entities.camera, placement.origin},
		                                                     {rig.entities.look, placement.look}};
		for (const auto &[index, place] : expected) {
			const tfdemo::Entity *entity = state.entity(index);
			std::string what = "rig " + std::to_string(rig.rig) + "'s entity " + std::to_string(index) +
			                   " at server tick " + std::to_string(tick);
			if (entity == nullptr || !entity->in_pvs) {
				throw LabError(what + " is missing");
			}
			if (entity->server_class->name != kRigClass) {
				throw LabError(what + " is a " + entity->server_class->name);
			}
			const tfdemo::PropValue *model = entity->find("m_nModelIndex");
			if (model == nullptr || !model->is_int() || model->as_int() != layout.modelIndex) {
				throw LabError(what + " has another model");
			}
			const tfdemo::PropValue *origin = entity->find("m_vecOrigin");
			tfdemo::Vector want{place.x, place.y, place.z - director::kRigViewHeight};
			double error = origin && origin->is_vector() ? Distance(origin->as_vector(), want) : 1e9;
			if (error > kOriginTolerance) {
				throw LabError(what + " is " + std::to_string(error) + " units from its pose");
			}
			worst = std::max(worst, error);
			samples++;
		}
	}
	return worst;
}

}  // namespace

BakeCheck CheckBakedDemo(const std::vector<uint8_t> &original, const std::vector<uint8_t> &baked,
                         const BakePlan &plan, const DemoLayout &layout) {
	std::set<int> rigEntities;
	for (const BakedRig &rig : plan.rigs) {
		rigEntities.insert(rig.entities.camera);
		rigEntities.insert(rig.entities.look);
	}
	tfdemo::ParseOptions options;
	options.temp_entities = false;
	options.sounds = false;
	tfdemo::DemoParser originalParser(tfdemo::DemoFile(tfdemo::Bytes::copy(original.data(), original.size())),
	                                  options);
	tfdemo::DemoParser bakedParser(tfdemo::DemoFile(tfdemo::Bytes::copy(baked.data(), baked.size())), options);
	FrameRecorder originalFrames(rigEntities);
	FrameRecorder bakedFrames(rigEntities);

	std::vector<PlacedEvent> expected = PlaceEvents(plan.events, layout.frames);
	size_t nextExpected = 0;
	BakeCheck check;
	for (bool more = true; more;) {
		more = originalParser.step(originalFrames);
		bool bakedMore = bakedParser.step(bakedFrames);
		while (bakedMore && bakedFrames.IsInsertedBefore(originalFrames)) {
			for (const EventRecord &event : bakedFrames.events_) {
				if (nextExpected >= expected.size()) {
					throw LabError("the baked demo has an extra " + event.name + " at demo tick " +
					               std::to_string(bakedFrames.packet_->tick));
				}
				const PlacedEvent &want = expected[nextExpected++];
				tfdemo::GameEvent wantEvent = DirectorEvent(want.broadcast, bakedParser.state().game_events());
				if (want.demoTick != bakedFrames.packet_->tick ||
				    !(event == EventRecord{wantEvent.name(), wantEvent.values})) {
					throw LabError("director event " + std::to_string(nextExpected) + " (" + wantEvent.name() +
					               " at demo tick " + std::to_string(want.demoTick) + ") is not as planned at demo tick " +
					               std::to_string(bakedFrames.packet_->tick));
				}
				check.events++;
			}
			bakedMore = bakedParser.step(bakedFrames);
		}
		if (!originalFrames.packet_) {
			break;
		}
		const tfdemo::Packet &frame = *originalFrames.packet_;
		if (!bakedFrames.packet_ || bakedFrames.packet_->type != frame.type || bakedFrames.packet_->tick != frame.tick) {
			throw LabError("the baked demo has another frame where the original has its " + FrameName(frame) + (bakedFrames.packet_ ? " (baked: " + FrameName(*bakedFrames.packet_) + ")" : std::string()));
		}
		if (bakedFrames.changes_ != originalFrames.changes_) {
			throw LabError("the entities differ in the " + FrameName(frame));
		}
		if (bakedFrames.events_ != originalFrames.events_) {
			throw LabError("the game events differ in the " + FrameName(frame));
		}
		if (bakedFrames.hasEntities_ && !plan.rigs.empty()) {
			check.maxOriginError =
			    std::max(check.maxOriginError, CheckRigEntities(bakedParser.state(), plan, layout, check.rigSamples));
		}
		check.frames++;
		if (more != bakedMore) {
			throw LabError("the baked demo ends elsewhere than the original, after the " + FrameName(frame));
		}
	}
	if (nextExpected != expected.size()) {
		throw LabError("the baked demo has " + std::to_string(nextExpected) + " of the " +
		               std::to_string(expected.size()) + " director events");
	}
	return check;
}

}  // namespace lab
