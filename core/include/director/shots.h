// Copyright 2026 ETF2L Contributors, Dave
//
// The shot model (shots.inc): a Shot is a complete description of what
// spectators should see, and becomes one or two broadcasts, the director
// commands a game server sends through SourceTV Manager (which stays with
// the game server: SendBroadcast).
#pragma once

#include <array>
#include <string>

#include "director/math.h"

namespace director {

// Third person chase parameters, close to what Valve's director uses.
constexpr int kChaseDistance = 96;  // CHASE_DISTANCE
constexpr int kChasePhi = 20;       // CHASE_PHI
constexpr int kChaseTheta = 0;      // CHASE_THETA

enum class ShotKind {
	FirstPerson,
	Chase,
	Fixed,
	Rig,  // a moving camera rig, see rigs.h
};

// "first_person", "chase", "fixed" or "rig" (ShotKindName).
const char *ShotKindName(ShotKind kind);

// Zeroed until Reset or a Set method, as the plugin's.
struct Shot {
	ShotKind kind = ShotKind::FirstPerson;
	int target = 0;   // primary player, or 0 for an untargeted fixed shot
	int target2 = 0;  // secondary player for chase shots, 0 for none
	Vec3 position;    // fixed shots only
	Vec3 angles;      // fixed shots only, pitch and yaw
	float fov = 0.0f; // fixed shots only
	int rig = 0;      // rig shots only
	float duration = 0.0f;  // seconds the shot should be held
	std::string reason;

	void SetFirstPerson(int target, float duration, const std::string &reason);
	void SetChase(int target, int target2, float duration, const std::string &reason);
	void SetFixed(Vec3 position, Vec3 angles, float fov, int target, float duration, const std::string &reason);
	void SetRig(int rig, int target, float duration, const std::string &reason);
	// First person, rig -1, no targets, zero position and angles, fov 90.
	void Reset();
};

// One director command a shot broadcasts: an hltv_chase or an hltv_fixed
// event, with the fields SourceTV Manager's forced shots give it.
struct Broadcast {
	bool isFixed = false;
	// chase: the entity followed, and the one looked at or 0
	int target1 = 0;
	int target2 = 0;
	int distance = 0;
	int phi = 0;
	int theta = 0;
	bool inEye = false;
	// fixed: the camera, and the entity it looks at or 0
	Vec3 position;
	Vec3 angles;
	float fov = 0.0f;
	int target = 0;

	void SetChase(int target1, int target2, int distance, int phi, int theta, bool inEye);
	void SetFixed(Vec3 position, Vec3 angles, float fov, int target);
};

constexpr int kMaxShotBroadcasts = 2;  // MAX_SHOT_BROADCASTS
using ShotBroadcastList = std::array<Broadcast, kMaxShotBroadcasts>;

// The director commands of the shot, in their order; returns how many, 0
// when the shot cannot be broadcast (a rig without its entities).
//
// The HLTV client applies a fixed shot's angles and field of view only when
// it switches into fixed mode; a chase shot sent right before, which the
// client never shows, makes every fixed shot a switch into fixed mode.
// modeResetTarget is any entity a chase shot may use.
int ShotBroadcasts(const Shot &shot, bool afterFixedShot, int modeResetTarget, int rigCamera, int rigLook,
                   ShotBroadcastList &broadcasts);

}  // namespace director
