// Copyright 2026 ETF2L Contributors, Dave
//
// Player snapshots (snapshots.inc): where everyone was and how they were
// doing, sampled at a fixed interval and stamped with the server tick. One
// list per client, in tick order, so the state at any tick in the window can
// be looked up. Samples come from the caller: the live engine reads
// (ReadPlayerSample) stay with the game server.
#pragma once

#include <array>
#include <vector>

#include "director/math.h"

namespace director {

// MAXPLAYERS of SourceMod 1.12 for TF2. Clients are 1 to kMaxPlayers.
constexpr int kMaxPlayers = 101;

// TFTeam numbers.
constexpr int kTeamUnassigned = 0;
constexpr int kTeamSpectator = 1;
constexpr int kTeamRed = 2;
constexpr int kTeamBlue = 3;

// TFClassType numbers.
constexpr int kClassUnknown = 0;
constexpr int kClassScout = 1;
constexpr int kClassSniper = 2;
constexpr int kClassSoldier = 3;
constexpr int kClassDemoman = 4;
constexpr int kClassMedic = 5;
constexpr int kClassHeavy = 6;
constexpr int kClassPyro = 7;
constexpr int kClassSpy = 8;
constexpr int kClassEngineer = 9;

struct PlayerSample {
	int tick = 0;
	Vec3 origin;
	int health = 0;
	int team = 0;
	int playerClass = kClassUnknown;  // the plugin's `class`, a TFClassType number
	bool alive = false;
	int healers = 0;
	float uberCharge = 0.0f;   // 0.0 to 1.0, medics only
	float angles[2] = {0.0f, 0.0f};  // eye pitch and yaw
	bool onGround = false;
};

class Snapshots {
public:
	void Clear();
	// Adds a sample taken elsewhere, for example read back from a log, in tick
	// order per client: appended, or an older one inserted after the client's
	// samples of its tick and older ones. Returns false for a client outside
	// 1 to kMaxPlayers.
	bool Add(int client, const PlayerSample &sample);
	// Drops samples older than tick, but keeps the newest one before it so a
	// lookup at tick still finds a sample.
	void Prune(int tick);
	// The newest sample at or before tick. Returns false if there is none.
	bool GetAt(int client, int tick, PlayerSample &sample) const;
	// The state at tick between the samples around it: position and view
	// angles blended, everything else from the earlier sample. A player who
	// died or respawned in between keeps the earlier sample's position.
	// Returns false if there is no sample at or before tick.
	bool GetInterpolated(int client, int tick, PlayerSample &sample) const;
	// The tick of the first sample from fromTick to toTick that shows the
	// client dead after being alive at fromTick, 0 if they stay alive or were
	// never alive.
	int FirstDeathBetween(int client, int fromTick, int toTick) const;
	bool GetLatest(int client, PlayerSample &sample) const;
	// The client's samples after fromTick up to toTick, in tick order,
	// appended to samples.
	void AppendBetween(int client, int fromTick, int toTick, std::vector<PlayerSample> &samples) const;
	// How many samples a client has; 0 for a client out of range.
	int Length(int client) const;

private:
	using Samples = std::vector<PlayerSample>;

	static bool IsClient(int client) { return client >= 1 && client <= kMaxPlayers; }

	std::array<Samples, kMaxPlayers + 1> samples_;
};

}  // namespace director
