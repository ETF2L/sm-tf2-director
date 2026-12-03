// Copyright 2026 ETF2L Contributors, Dave
//
// The wide rig program (rig_wide.inc): frames the biggest group of players
// with enemies near them, else the contested point, from above and behind
// the attacking team. Its spot on an orbit around the focus is scored by how
// many of the fight's players it sees and how much room it has, kept while it
// stays good, and changed by sweeping along the orbit; it jumps only when its
// view stays blocked or the fight moves far away.
#include <stdexcept>
#include <string>

#include "director/rig_math.h"
#include "director/rig_programs.h"
#include "director/world.h"
#include "rig_shared.h"

namespace director {

namespace {

// High and behind the attacking side, as wide as the fight is.
constexpr float kWidePitch = 30.0f;
constexpr float kWideMinDistance = 550.0f;
constexpr float kWideMaxDistance = 1250.0f;
constexpr float kWideSpreadFactor = 1.0f;
constexpr float kWideFocusOmega = 1.6f;
constexpr float kWideSideOmega = 0.5f;
constexpr float kWideFightRadius = 1000.0f;
constexpr int kWideFramedFightBonus = 2;
constexpr float kWideIdleSpread = 500.0f;
constexpr float kWideFocusHeight = 40.0f;
constexpr float kWideFocusWallGap = 16.0f;
constexpr float kWideTeleportDistance = 1500.0f;
constexpr float kWideSwitchSeconds = 2.0f;
constexpr float kWideOrbitOmega = 3.0f;
constexpr float kWideSearchSeconds = 0.5f;
constexpr float kWideSwitchMargin = 12.0f;
constexpr float kWideScorePerPlayer = 10.0f;
constexpr float kWideScoreRoom = 20.0f;
constexpr float kWideScoreOrder = 0.2f;
constexpr float kWideRoomDistance = 160.0f;
constexpr int kWideChoices = 144;
constexpr int kWideScoredChoices = 12;
// Something passing between camera and action for a moment is natural; the
// rig gives its spot up only when its view stays blocked.
constexpr float kWideBriefOcclusionSeconds = 0.6f;
constexpr float kWideBlockedSeconds = 1.0f;

constexpr int kTeamSlots = 4;

// The plugin's distance of a fight of spread, clamped to the wide distances.
float WideDistanceOf(float spread) {
	float distance = spread * kWideSpreadFactor + kWideMinDistance * 0.7f;
	return RigClamp(distance, kWideMinDistance, kWideMaxDistance);
}

// WideChoiceOrbit: choices run over the yaw offsets first, then shorter
// distances, then other pitches; the short, low ones fit fights under a roof.
void WideChoiceOrbit(int choice, float sideYaw, float distance, float &yaw, float &pitch, float &orbitDistance) {
	static const float yawOffsets[] = {0.0f, 25.0f, -25.0f, 50.0f, -50.0f, 90.0f, -90.0f, 140.0f, -140.0f};
	constexpr int yawCount = sizeof(yawOffsets) / sizeof(yawOffsets[0]);
	static const float distanceShares[] = {1.0f, 0.7f, 0.45f, 0.28f};
	constexpr int distanceCount = sizeof(distanceShares) / sizeof(distanceShares[0]);
	static const float pitches[] = {kWidePitch, 45.0f, 15.0f, 60.0f};

	int yawIndex = choice % yawCount;
	int distanceIndex = (choice / yawCount) % distanceCount;
	int pitchIndex = choice / (yawCount * distanceCount);

	yaw = sideYaw + yawOffsets[yawIndex];
	pitch = pitches[pitchIndex];
	orbitDistance = distance * distanceShares[distanceIndex];
}

Vec3 WideChoicePoint(int choice, Vec3 look, float sideYaw, float distance) {
	float yaw, pitch, orbitDistance;
	WideChoiceOrbit(choice, sideYaw, distance, yaw, pitch, orbitDistance);
	return RigOrbitPoint(look, yaw, pitch, orbitDistance);
}

// IsWideChoiceClear: true if the spot sees look, one trace, for the steps
// between searches.
bool IsWideChoiceClear(int choice, Vec3 look, float sideYaw, float distance, const World &world) {
	Vec3 candidate = WideChoicePoint(choice, look, sideYaw, distance);
	Vec3 clear;
	return RigClearPathWithHull(world, look, candidate, kRigHullChoose, clear);
}

// RoomAround: 0 to 1, how much of a small box of space around position is
// free, measured by short traces up, down and to the sides.
float RoomAround(Vec3 position, const World &world) {
	static const Vec3 directions[] = {{0.0f, 0.0f, 1.0f},  {1.0f, 0.0f, 0.0f},  {-1.0f, 0.0f, 0.0f},
	                                  {0.0f, 1.0f, 0.0f},  {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f, -1.0f}};
	constexpr int directionCount = sizeof(directions) / sizeof(directions[0]);

	float free = 0.0f;
	for (int index = 0; index < directionCount; index++) {
		Vec3 end;
		for (int axis = 0; axis < 3; axis++) {
			end[axis] = position[axis] + directions[index][axis] * kWideRoomDistance;
		}

		Vec3 reached;
		RigClearPath(world, position, end, reached);
		free += Distance(position, reached) / kWideRoomDistance;
	}

	return free / static_cast<float>(directionCount);
}

// KeepVisibleFrom: moves point back towards from until from sees it, off the
// wall in between, so that a look point gliding between two places never
// ends up in a wall.
void KeepVisibleFrom(Vec3 from, Vec3 &point, const World &world) {
	Vec3 visible;
	if (RigClearPathWithHull(world, from, point, kRigHullChoose, visible)) {
		return;
	}

	float reach = Distance(from, visible);
	float share = reach > kWideFocusWallGap ? (reach - kWideFocusWallGap) / Distance(from, point) : 0.0f;
	Vec3 target = point;
	point = RigLerp(from, target, share);
}

// MoveAlongOrbit: the camera moves on its orbit around the look point, so it
// sweeps around the action instead of cutting through what lies between two
// spots. Only when its view stays blocked, and a clear spot exists, or on a
// new scene does it jump to the chosen spot.
void MoveAlongOrbit(RigState &rig, bool newScene, bool clear, float wantedYaw, float wantedPitch,
                    float wantedDistance, float dt, const World &world) {
	Vec3 current = RigOrbitPoint(rig.look, rig.yaw, rig.pitch, rig.distance);
	Vec3 seen;
	bool currentClear = RigClearPathWithHull(world, rig.look, current, kRigHullKeep, seen);
	rig.blockedSeconds = currentClear ? 0.0f : rig.blockedSeconds + dt;

	if (newScene || (clear && rig.blockedSeconds > kWideBlockedSeconds)) {
		rig.jumpCause = newScene ? RigJump::NewScene : RigJump::Blocked;
		rig.yaw = wantedYaw;
		rig.pitch = wantedPitch;
		rig.distance = wantedDistance;
		rig.yawRate = rig.pitchRate = rig.distanceRate = 0.0f;
		rig.jumped = true;
		return;
	}

	RigSpringAngle(rig.yaw, rig.yawRate, wantedYaw, kWideOrbitOmega, dt);
	RigSpring(rig.pitch, rig.pitchRate, wantedPitch, kWideOrbitOmega, dt);
	RigSpring(rig.distance, rig.distanceRate, wantedDistance, kWideOrbitOmega, dt);
}

// CountEngagedNear: players of either team with an enemy within the fight
// radius, near position.
int CountEngagedNear(const std::array<Vec3, kMaxPlayers + 1> &positions, const std::array<int, kMaxPlayers + 1> &teams,
                     int count, Vec3 position) {
	int engaged = 0;
	for (int i = 0; i < count; i++) {
		if (Distance(positions[i], position) > kWideFightRadius) {
			continue;
		}

		for (int j = 0; j < count; j++) {
			if (teams[j] != teams[i] && Distance(positions[i], positions[j]) <= kWideFightRadius) {
				engaged++;
				break;
			}
		}
	}

	return engaged;
}

// FindBusiestPlayer: the player with the most engaged players around, -1 if
// none has an enemy near; engaged receives their count. The fight the rig
// already frames keeps it unless another is clearly bigger.
int FindBusiestPlayer(const RigState &rig, const std::array<Vec3, kMaxPlayers + 1> &positions,
                      const std::array<int, kMaxPlayers + 1> &teams, int count, int &engaged) {
	engaged = 0;
	int busiest = -1;
	int busiestWeight = 0;
	for (int i = 0; i < count; i++) {
		int engagedNear = CountEngagedNear(positions, teams, count, positions[i]);
		int weight = engagedNear;
		if (rig.running && Distance(positions[i], rig.look) <= kWideFightRadius) {
			weight += kWideFramedFightBonus;
		}
		if (weight > busiestWeight) {
			busiestWeight = weight;
			busiest = i;
			engaged = engagedNear;
		}
	}

	return busiest;
}

// SideBehindAttackers: from focus towards the attacking team, the team that
// does not own the contested point (RED on a neutral one), so the camera
// looks with the push.
Vec3 SideBehindAttackers(const Objective &objectiveStore, int tick, const Vec3 (&teamSum)[kTeamSlots],
                         const int (&teamCount)[kTeamSlots], Vec3 focus) {
	int attackers = kTeamRed;
	ObjectiveSample objective;
	if (objectiveStore.GetAt(tick, objective) && objective.contestedPoint != kNoPoint &&
	    OwnerOf(objective, objective.contestedPoint) == kTeamRed) {
		attackers = kTeamBlue;
	}
	int defenders = attackers == kTeamRed ? kTeamBlue : kTeamRed;

	Vec3 side;
	if (teamCount[attackers] > 0 && teamCount[defenders] > 0) {
		Vec3 attackerCenter = teamSum[attackers] * (1.0f / static_cast<float>(teamCount[attackers]));
		Vec3 defenderCenter = teamSum[defenders] * (1.0f / static_cast<float>(teamCount[defenders]));
		side = attackerCenter - defenderCenter;
	} else if (teamCount[attackers] > 0) {
		side = teamSum[attackers] * (1.0f / static_cast<float>(teamCount[attackers]));
		side = side - focus;
	}

	side.z = 0.0f;
	if (Length(side) < 1.0f) {
		side.x = 1.0f;
		side.y = 0.0f;
	}
	return NativeNormalizeVector(side);
}

}  // namespace

RigPrograms::AlivePlayers RigPrograms::CollectAlivePlayers(const Snapshots &snapshots, int tick) {
	AlivePlayers players;
	for (int client = 1; client <= kMaxPlayers; client++) {
		PlayerSample sample;
		if (!snapshots.GetAt(client, tick, sample) || !sample.alive || sample.team < kTeamRed ||
		    sample.team > kTeamBlue) {
			continue;
		}

		players.positions[static_cast<size_t>(players.count)] = sample.origin;
		players.teams[static_cast<size_t>(players.count)] = sample.team;
		players.count++;
	}
	return players;
}

void RigPrograms::StepWide(RigState &rig, const RigInputs &inputs, int tick, float dt) {
	const World &world = inputs.world;
	Vec3 focus;
	Vec3 side;
	float spread = 0.0f;
	if (!FindWideFocus(rig, inputs, tick, focus, side, spread)) {
		rig.running = false;
		return;
	}

	float sideYaw = ArcTangent2(side.y, side.x) * 180.0f / kFloatPi;
	float distance = WideDistanceOf(spread);

	// A focus far away is a new scene: cut there instead of flying across the map.
	bool newScene = !rig.running || Distance(focus, rig.look) > kWideTeleportDistance;
	if (newScene) {
		rig.running = true;
		rig.look = focus;
		rig.lookVelocity = Vec3{};
		rig.sideYaw = sideYaw;
		rig.sideYawRate = 0.0f;
		rig.choice = 0;
		rig.betterSeconds = 0.0f;
	}

	for (int axis = 0; axis < 3; axis++) {
		RigSpring(rig.look[axis], rig.lookVelocity[axis], focus[axis], kWideFocusOmega, dt);
	}
	KeepVisibleFrom(focus, rig.look, world);
	RigSpringAngle(rig.sideYaw, rig.sideYawRate, sideYaw, kWideSideOmega, dt);

	float wantedYaw, wantedPitch, wantedDistance;
	bool clear = ChooseWideOrbit(rig, distance, dt, world, wantedYaw, wantedPitch, wantedDistance);

	MoveAlongOrbit(rig, newScene, clear, wantedYaw, wantedPitch, wantedDistance, dt, world);
	rig.origin = RigOrbitPoint(rig.look, rig.yaw, rig.pitch, rig.distance);
	Vec3 seen;
	bool seesNow = RigClearPathWithHull(world, rig.look, rig.origin, kRigHullKeep, seen);
	rig.usable = clear && (seesNow || rig.blockedSeconds < kWideBriefOcclusionSeconds);
}

// Picks where on its orbit the wide camera wants to be: the spot that sees
// the most players of the fight, with room around it, nearest the wanted
// side. The search runs a few times a second; in between, and while no spot
// is clearly better for a while, the rig keeps the spot it holds, so the
// camera does not hop between near equals. Returns false when no spot sees
// the look point; the orbit then is the first one tried.
bool RigPrograms::ChooseWideOrbit(RigState &rig, float distance, float dt, const World &world, float &yaw,
                                  float &pitch, float &orbitDistance) const {
	rig.searchSeconds += dt;
	bool keptClear = IsWideChoiceClear(rig.choice, rig.look, rig.sideYaw, distance, world);
	if (keptClear && rig.searchSeconds < kWideSearchSeconds) {
		WideChoiceOrbit(rig.choice, rig.sideYaw, distance, yaw, pitch, orbitDistance);
		return true;
	}
	rig.searchSeconds = 0.0f;

	int best = BestWideChoice(rig.look, rig.sideYaw, distance, world);
	if (best == -1) {
		rig.betterSeconds = 0.0f;
		WideChoiceOrbit(0, rig.sideYaw, distance, yaw, pitch, orbitDistance);
		return false;
	}

	float bestScore = ScoreWideChoice(best, rig.look, rig.sideYaw, distance, world);
	float keptScore = ScoreWideChoice(rig.choice, rig.look, rig.sideYaw, distance, world);
	if (!keptClear) {
		rig.choice = best;
		rig.betterSeconds = 0.0f;
	} else if (bestScore > keptScore + kWideSwitchMargin) {
		rig.betterSeconds += kWideSearchSeconds;
		if (rig.betterSeconds >= kWideSwitchSeconds) {
			rig.choice = best;
			rig.betterSeconds = 0.0f;
		}
	} else {
		rig.betterSeconds = 0.0f;
	}

	WideChoiceOrbit(rig.choice, rig.sideYaw, distance, yaw, pitch, orbitDistance);
	return true;
}

bool RigPrograms::WideBestSpot(const RigInputs &inputs, int tick, Vec3 look, float sideYaw, Vec3 &origin) {
	AlivePlayers players = CollectAlivePlayers(inputs.snapshots, tick);

	wideSubjectCount_ = 0;
	float spread = kWideIdleSpread;
	for (int i = 0; i < players.count; i++) {
		float distance = Distance(players.positions[static_cast<size_t>(i)], look);
		if (distance <= kWideFightRadius) {
			AddWideSubject(players.positions[static_cast<size_t>(i)]);
			spread = distance > spread ? distance : spread;
		}
	}

	float distance = WideDistanceOf(spread);
	int best = BestWideChoice(look, sideYaw, distance, inputs.world);
	if (best == -1) {
		return false;
	}

	origin = WideChoicePoint(best, look, sideYaw, distance);
	return true;
}

// The best scored of the first few clear spots, -1 if none is clear. Only
// those are scored in full: seeing the players costs a trace per player.
int RigPrograms::BestWideChoice(Vec3 look, float sideYaw, float distance, const World &world) const {
	int best = -1;
	float bestScore = -1.0f;
	int scored = 0;
	for (int choice = 0; choice < kWideChoices && scored < kWideScoredChoices; choice++) {
		float score = ScoreWideChoice(choice, look, sideYaw, distance, world);
		if (score < 0.0f) {
			continue;
		}

		scored++;
		if (score > bestScore) {
			best = choice;
			bestScore = score;
		}
	}

	return best;
}

int RigPrograms::DebugClearChoices(Vec3 look, float distance, const World &world, int &firstClear) const {
	firstClear = -1;
	int clearCount = 0;
	for (int choice = 0; choice < kWideChoices; choice++) {
		if (ScoreWideChoice(choice, look, 0.0f, distance, world) >= 0.0f) {
			clearCount++;
			if (firstClear == -1) {
				firstClear = choice;
			}
		}
	}
	return clearCount;
}

// How good a spot is, -1 when it does not see the look point: players of the
// fight it sees count most, then room around the camera (a camera pressed
// against a ceiling or wall shows mostly that), then the order of preference.
float RigPrograms::ScoreWideChoice(int choice, Vec3 look, float sideYaw, float distance, const World &world) const {
	Vec3 candidate = WideChoicePoint(choice, look, sideYaw, distance);
	Vec3 clear;
	if (!RigClearPathWithHull(world, look, candidate, kRigHullChoose, clear)) {
		return -1.0f;
	}

	int seen = 0;
	for (int index = 0; index < wideSubjectCount_; index++) {
		if (RigClearPath(world, candidate, wideSubjects_[static_cast<size_t>(index)], clear)) {
			seen++;
		}
	}

	float room = RoomAround(candidate, world);
	return static_cast<float>(seen) * kWideScorePerPlayer + room * kWideScoreRoom -
	       static_cast<float>(choice) * kWideScoreOrder;
}

// The point the wide rig frames, the direction it looks from and how wide the
// action is: the biggest group of players that have enemies close by, else
// the contested point.
bool RigPrograms::FindWideFocus(const RigState &rig, const RigInputs &inputs, int tick, Vec3 &focus, Vec3 &side,
                                float &spread) {
	AlivePlayers players = CollectAlivePlayers(inputs.snapshots, tick);
	const auto &positions = players.positions;
	wideSubjectCount_ = 0;

	int anchorEngaged = 0;
	int anchor = FindBusiestPlayer(rig, positions, players.teams, players.count, anchorEngaged);
	if (anchor == -1 || anchorEngaged < 3) {
		return FocusOnContestedPoint(inputs, tick, players, focus, side, spread);
	}

	focus = Vec3{};
	Vec3 teamSum[kTeamSlots] = {};
	int teamCount[kTeamSlots] = {0, 0, 0, 0};
	int members = 0;
	Vec3 anchorPosition = positions[static_cast<size_t>(anchor)];
	for (int i = 0; i < players.count; i++) {
		Vec3 position = positions[static_cast<size_t>(i)];
		if (Distance(position, anchorPosition) > kWideFightRadius) {
			continue;
		}
		int team = players.teams[static_cast<size_t>(i)];
		focus = focus + position;
		teamSum[team] = teamSum[team] + position;
		teamCount[team]++;
		members++;
		AddWideSubject(position);
	}
	focus = focus * (1.0f / static_cast<float>(members));

	spread = 0.0f;
	for (int i = 0; i < players.count; i++) {
		float distance = Distance(positions[static_cast<size_t>(i)], focus);
		if (distance <= kWideFightRadius && distance > spread) {
			spread = distance;
		}
	}
	focus.z += kWideFocusHeight;

	// The centroid of players on two floors can lie inside a wall or a floor;
	// the rig looks at the part of it the busiest player can see.
	Vec3 eye = anchorPosition;
	eye.z += kWideFocusHeight;
	KeepVisibleFrom(eye, focus, inputs.world);

	side = SideBehindAttackers(inputs.objective, tick, teamSum, teamCount, focus);
	return true;
}

bool RigPrograms::FocusOnContestedPoint(const RigInputs &inputs, int tick, const AlivePlayers &players, Vec3 &focus,
                                        Vec3 &side, float &spread) {
	ObjectiveSample objective;
	if (!inputs.objective.GetAt(tick, objective) || objective.contestedPoint == kNoPoint) {
		return false;
	}

	// Objective_GetPoint read the live server, also in a replay; the point's
	// state comes from the recorded samples at the step's tick.
	ControlPointState point;
	if (!inputs.objective.PointAt(objective.contestedPoint, tick, point)) {
		return false;
	}

	focus = point.position;
	focus.z += kWideFocusHeight;
	spread = kWideIdleSpread;

	Vec3 teamSum[kTeamSlots] = {};
	int teamCount[kTeamSlots] = {0, 0, 0, 0};
	for (int i = 0; i < players.count; i++) {
		Vec3 position = players.positions[static_cast<size_t>(i)];
		int team = players.teams[static_cast<size_t>(i)];
		teamSum[team] = teamSum[team] + position;
		teamCount[team]++;
		if (Distance(position, focus) <= kWideFightRadius) {
			AddWideSubject(position);
		}
	}

	side = SideBehindAttackers(inputs.objective, tick, teamSum, teamCount, focus);
	return true;
}

void RigPrograms::AddWideSubject(Vec3 position) {
	Vec3 &subject = wideSubjects_[static_cast<size_t>(wideSubjectCount_)];
	subject = position;
	subject.z += kWideFocusHeight;
	wideSubjectCount_++;
}

}  // namespace director
