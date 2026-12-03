// Copyright 2026 ETF2L Contributors, Dave
#include "director/timeline.h"

#include <stdexcept>
#include <string>

#include "tick_order.h"

namespace director {

namespace {

constexpr FactKind kLastFactKind = FactKind::Jump;

}  // namespace

const char *FactKindName(FactKind kind) {
	switch (kind) {
		case FactKind::Kill:
			return "kill";
		case FactKind::Damage:
			return "damage";
		case FactKind::UberDeploy:
			return "uber_deploy";
		case FactKind::MedicDeath:
			return "medic_death";
		case FactKind::CapStart:
			return "cap_start";
		case FactKind::CapBlocked:
			return "cap_blocked";
		case FactKind::Captured:
			return "captured";
		case FactKind::RoundStart:
			return "round_start";
		case FactKind::RoundActive:
			return "round_active";
		case FactKind::RoundWin:
			return "round_win";
		case FactKind::Jump:
			return "jump";
	}
	return "";
}

bool FactKindFromName(std::string_view name, FactKind &kind) {
	for (int candidate = 0; candidate <= static_cast<int>(kLastFactKind); candidate++) {
		FactKind candidateKind = static_cast<FactKind>(candidate);
		if (name == FactKindName(candidateKind)) {
			kind = candidateKind;
			return true;
		}
	}
	return false;
}

void Fact::Set(int tick, FactKind kind, int actor, int affected, int amount, int point, int team) {
	this->tick = tick;
	this->kind = kind;
	this->actor = actor;
	this->affected = affected;
	this->amount = amount;
	this->point = point;
	this->team = team;
	this->detail = 0;
}

void Timeline::Add(const Fact &fact) {
	detail::InsertInTickOrder(facts_, fact);
}

const Fact &Timeline::Get(int index) const {
	if (index < 0 || index >= Length()) {
		throw std::logic_error("timeline fact " + std::to_string(index) + " of " + std::to_string(Length()));
	}
	return facts_[static_cast<size_t>(index)];
}

void Timeline::Prune(int tick) {
	int dropCount = FirstIndexAtOrAfter(tick);
	facts_.erase(facts_.begin(), facts_.begin() + dropCount);
}

int Timeline::FirstIndexAtOrAfter(int tick) const {
	return detail::FirstIndexAtOrAfter(facts_, tick);
}

}  // namespace director
