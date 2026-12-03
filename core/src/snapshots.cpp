// Copyright 2026 ETF2L Contributors, Dave
#include "director/snapshots.h"

#include "tick_order.h"

namespace director {

void Snapshots::Clear() {
	for (Samples &samples : samples_) {
		samples.clear();
	}
}

bool Snapshots::Add(int client, const PlayerSample &sample) {
	if (!IsClient(client)) {
		return false;
	}
	detail::InsertInTickOrder(samples_[client], sample);
	return true;
}

// The plugin prunes clients 1 to MaxClients of the server it runs on; every
// client the store can hold is pruned here.
void Snapshots::Prune(int tick) {
	for (int client = 1; client <= kMaxPlayers; client++) {
		Samples &samples = samples_[client];
		int keepFrom = detail::FirstIndexAtOrAfter(samples, tick) - 1;
		if (keepFrom <= 0) {
			continue;
		}
		samples.erase(samples.begin(), samples.begin() + keepFrom);
	}
}

bool Snapshots::GetAt(int client, int tick, PlayerSample &sample) const {
	if (!IsClient(client)) {
		return false;
	}
	const Samples &samples = samples_[client];
	int index = detail::FirstIndexAtOrAfter(samples, tick + 1) - 1;
	if (index < 0) {
		return false;
	}
	sample = samples[static_cast<size_t>(index)];
	return true;
}

bool Snapshots::GetInterpolated(int client, int tick, PlayerSample &sample) const {
	if (!IsClient(client)) {
		return false;
	}
	const Samples &samples = samples_[client];
	int next = detail::FirstIndexAtOrAfter(samples, tick + 1);
	if (next == 0) {
		return false;
	}

	sample = samples[static_cast<size_t>(next - 1)];
	if (next >= static_cast<int>(samples.size())) {
		return true;
	}

	const PlayerSample &later = samples[static_cast<size_t>(next)];
	if (later.alive != sample.alive || later.tick <= sample.tick) {
		return true;
	}

	float share = static_cast<float>(tick - sample.tick) / static_cast<float>(later.tick - sample.tick);
	for (int axis = 0; axis < 3; axis++) {
		sample.origin[axis] += (later.origin[axis] - sample.origin[axis]) * share;
	}
	sample.angles[0] += (later.angles[0] - sample.angles[0]) * share;
	sample.angles[1] += WrappedDifference(later.angles[1], sample.angles[1]) * share;
	return true;
}

int Snapshots::FirstDeathBetween(int client, int fromTick, int toTick) const {
	PlayerSample start;
	if (!GetAt(client, fromTick, start) || !start.alive) {
		return 0;
	}

	const Samples &samples = samples_[client];
	for (size_t index = static_cast<size_t>(detail::FirstIndexAtOrAfter(samples, fromTick + 1)); index < samples.size();
	     index++) {
		const PlayerSample &sample = samples[index];
		if (sample.tick > toTick) {
			break;
		}
		if (!sample.alive) {
			return sample.tick;
		}
	}
	return 0;
}

bool Snapshots::GetLatest(int client, PlayerSample &sample) const {
	if (!IsClient(client) || samples_[client].empty()) {
		return false;
	}
	sample = samples_[client].back();
	return true;
}

void Snapshots::AppendBetween(int client, int fromTick, int toTick, std::vector<PlayerSample> &samples) const {
	if (!IsClient(client)) {
		return;
	}

	const Samples &list = samples_[static_cast<size_t>(client)];
	size_t first = static_cast<size_t>(detail::FirstIndexAtOrAfter(list, fromTick + 1));
	for (size_t index = first; index < list.size(); index++) {
		if (list[index].tick > toTick) {
			break;
		}
		samples.push_back(list[index]);
	}
}

int Snapshots::Length(int client) const {
	return IsClient(client) ? static_cast<int>(samples_[client].size()) : 0;
}

}  // namespace director
