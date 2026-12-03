// Copyright 2026 ETF2L Contributors, Dave
//
// The planned wide and point rigs. The wide rig keeps the causal wide rig's
// look point (rig_wide.cpp frames the fight), with a camera spot chosen for
// the coming seconds: the spot that sees the most of the players around the
// look point there, with room around it, near the causal rig's side. A spot
// that will lose its view soon is given up for a new one, which the camera
// flies to. The point rig stands low behind the group of the team capturing
// the point and looks ahead, where that team goes next.
#include <algorithm>
#include <cmath>
#include <functional>

#include "director/planned_rigs.h"
#include "director/rig_math.h"
#include "director/world.h"
#include "rig_shared.h"

namespace director {

namespace {

constexpr float kWideSubjectRadius = 1000.0f;
// Where the enemies come from is their mean place at this step.
constexpr float kEnemyStepSeconds = 0.5f;
// The point rig's way ahead is followed in points this far apart.
constexpr float kRouteSampleUnits = 64.0f;
// A held spot is checked this often over spotFailAheadSeconds.
constexpr float kSpotCheckStepSeconds = 0.5f;

// The wide rig's spots: around the causal side, then shorter, then other
// pitches (as the causal wide rig's choices).
constexpr float kWideYawOffsets[] = {0.0f, 25.0f, -25.0f, 50.0f, -50.0f, 90.0f, -90.0f, 140.0f, -140.0f};
constexpr float kWideDistanceShares[] = {1.0f, 0.7f, 0.45f};
constexpr float kWidePitches[] = {0.0f, 45.0f, 15.0f, 60.0f};  // 0: the causal rig's own pitch

template <typename T, size_t N>
constexpr int CountOf(const T (&)[N]) {
	return static_cast<int>(N);
}

using LookFunction = std::function<bool(int tick, Vec3 &look)>;
using CameraFunction = std::function<Vec3(int choice, int tick, Vec3 look)>;

// The alive players' chests within radius of look at tick.
std::vector<Vec3> SubjectsNear(const Snapshots &snapshots, Vec3 look, int tick, float radius) {
	std::vector<Vec3> chests;
	for (int client = 1; client <= kMaxPlayers; client++) {
		PlayerSample sample;
		if (!snapshots.GetInterpolated(client, tick, sample) || !sample.alive || sample.team < kTeamRed) {
			continue;
		}
		Vec3 chest = sample.origin;
		chest.z += kChestHeight;
		if (Distance(chest, look) <= radius) {
			chests.push_back(chest);
		}
	}
	return chests;
}

// The best of the first spotMaxScored choices that have a view at fromTick,
// judged over the coming seconds, those with an open view first; -1 if none
// has a view. A spot farther than spotMaxFlightShare of a max_flight at
// speed (the rig's) is not taken. Once the step's trace budget is spent, the
// best of the choices judged so far.
int ChooseSpot(const PlanInputs &inputs, const SceneMemory &memory, int choices, const LookFunction &lookAt,
               const CameraFunction &cameraAt, const std::function<float(int choice)> &penaltyOf, float subjectRadius,
               float speed, int fromTick, const PlanTuning &tuning) {
	int judgeStep = std::max(1, inputs.Ticks(tuning.spotJudgeStepSeconds));
	int judgeUntil = std::min(fromTick + inputs.Ticks(tuning.spotJudgeSeconds), inputs.lookaheadTick);
	Vec3 firstLook;
	if (!lookAt(fromTick, firstLook)) {
		return -1;
	}

	SpotChoice<int> chosen;
	int scored = 0;
	float flightLimit = speed * tuning.maxFlightSeconds * tuning.spotMaxFlightShare;
	// With the step's trace budget spent, the best of the choices judged.
	for (int choice = 0; choice < choices && scored < tuning.spotMaxScored && !inputs.IsBudgetSpent(); choice++) {
		Vec3 camera = cameraAt(choice, fromTick, firstLook);
		float flight = memory.hasCamera ? Distance(memory.camera, camera) : 0.0f;
		if (flight > flightLimit || !HasWorldView(inputs.world, camera, firstLook, tuning)) {
			continue;
		}
		scored++;
		float score = RoomAroundCamera(camera, inputs.world, tuning.spotRoomDistance) * tuning.spotScoreRoom -
		              penaltyOf(choice) - flight / 100.0f * tuning.spotScorePerFlight100;
		Vec3 clear;
		bool hasPrevious = memory.hasCamera;
		Vec3 previous = memory.camera;
		int judged = 0;
		for (int tick = fromTick; tick <= judgeUntil; tick += judgeStep) {
			Vec3 look;
			if (!lookAt(tick, look)) {
				break;
			}
			Vec3 at = cameraAt(choice, tick, look);
			judged++;
			// A way that runs through a wall makes the camera fly around or cut.
			if (hasPrevious && !RigClearPathWithHull(inputs.world, previous, at, tuning.hull, clear)) {
				score -= 2.0f * tuning.spotScorePerSubject;
			}
			previous = at;
			hasPrevious = true;
			if (!HasWorldView(inputs.world, at, look, tuning)) {
				score -= tuning.spotScorePerSubject;
				continue;
			}
			std::vector<Vec3> subjects = SubjectsNear(inputs.snapshots, look, tick, subjectRadius);
			for (const Vec3 &subject : subjects) {
				score += Sees(inputs.world, at, subject) ? tuning.spotScorePerSubject / 2.0f : 0.0f;
			}
		}
		score /= static_cast<float>(std::max(1, judged)) / 4.0f;
		if (!chosen.CanTake(score)) {
			continue;
		}
		chosen.Offer(choice, score, IsViewOpen(camera, {firstLook}, inputs.world, tuning));
	}
	return chosen.Found() ? chosen.Best() : -1;
}

// True if the held spot keeps its view from fromTick over the fail-ahead
// time, its way through those seconds runs clear and the camera on air
// reaches it in a straight line.
bool SpotHolds(const PlanInputs &inputs, const SceneMemory &memory, const LookFunction &lookAt,
               const std::function<Vec3(int, Vec3)> &cameraAt, int fromTick, const PlanTuning &tuning) {
	int step = std::max(1, inputs.Ticks(kSpotCheckStepSeconds));
	int until = std::min(fromTick + inputs.Ticks(tuning.spotFailAheadSeconds), inputs.lookaheadTick);
	bool hasPrevious = memory.hasCamera;
	Vec3 previous = memory.camera;
	for (int tick = fromTick; tick <= until; tick += step) {
		Vec3 look;
		if (!lookAt(tick, look)) {
			return true;
		}
		Vec3 camera = cameraAt(tick, look);
		Vec3 clear;
		if (!HasWorldView(inputs.world, camera, look, tuning) ||
		    (hasPrevious && !RigClearPathWithHull(inputs.world, previous, camera, tuning.hull, clear))) {
			return false;
		}
		previous = camera;
		hasPrevious = true;
	}
	return true;
}

// The causal rig's side, pitch and distance of its camera around its look.
void CausalOrbitAt(const Rigs &rigs, int rig, int tick, float &yaw, float &pitch, float &distance) {
	RigSample sample;
	yaw = 0.0f;
	pitch = 30.0f;
	distance = 800.0f;
	if (!rigs.GetAt(rig, tick, sample)) {
		return;
	}
	Vec3 offset = sample.origin - sample.look;
	distance = std::max(200.0f, Length(offset));
	yaw = RadToDeg(std::atan2(offset.y, offset.x));
	float flat = std::sqrt(offset.x * offset.x + offset.y * offset.y);
	pitch = RadToDeg(std::atan2(offset.z, flat));
}

void WideChoice(int choice, float &yawOffset, float &distanceShare, float &pitch, float causalPitch) {
	int yawCount = CountOf(kWideYawOffsets);
	int distanceCount = CountOf(kWideDistanceShares);
	yawOffset = kWideYawOffsets[choice % yawCount];
	distanceShare = kWideDistanceShares[(choice / yawCount) % distanceCount];
	float wanted = kWidePitches[choice / (yawCount * distanceCount)];
	pitch = wanted == 0.0f ? causalPitch : wanted;
}

std::vector<PlanTarget> TargetsAlong(const PlanInputs &inputs, int fromTick, int toTick, const PlanTuning &tuning,
                                     const LookFunction &lookAt, const std::function<Vec3(int, Vec3)> &cameraAt) {
	int count = (toTick - fromTick) / tuning.poseTicks + 1;
	std::vector<PlanTarget> targets(static_cast<size_t>(count));
	for (int index = 0; index < count; index++) {
		int tick = fromTick + index * tuning.poseTicks;
		Vec3 look;
		if (!lookAt(std::min(tick, inputs.lookaheadTick), look)) {
			continue;
		}
		PlanTarget &target = targets[static_cast<size_t>(index)];
		target.valid = true;
		target.look = look;
		target.anchor = look;
		target.origin = cameraAt(tick, look);
	}
	return targets;
}

}  // namespace

std::vector<PlanTarget> WideTargets(const PlanInputs &inputs, SceneMemory &memory, int fromTick, int toTick,
                                    const PlanTuning &tuning) {
	LookFunction lookAt = [&inputs](int tick, Vec3 &look) { return CausalLookAt(inputs.rigs, kRigWide, tick, look); };
	auto heldCamera = [&memory](int, Vec3 look) {
		return RigOrbitPoint(look, memory.yaw, memory.pitch, memory.distance);
	};

	int decideTick = inputs.broadcastTick;
	if (!memory.hasSpot || !SpotHolds(inputs, memory, lookAt, heldCamera, decideTick, tuning)) {
		float sideYaw, causalPitch, distance;
		CausalOrbitAt(inputs.rigs, kRigWide, decideTick, sideYaw, causalPitch, distance);
		int choices = CountOf(kWideYawOffsets) * CountOf(kWideDistanceShares) * CountOf(kWidePitches);
		// Never nearer than wideMinDistance: a wide shot stays wide.
		auto distanceOf = [&](float share) { return std::max(tuning.wideMinDistance, distance * share); };
		CameraFunction cameraAt = [&](int choice, int, Vec3 look) {
			float yawOffset, share, pitch;
			WideChoice(choice, yawOffset, share, pitch, causalPitch);
			return RigOrbitPoint(look, sideYaw + yawOffset, pitch, distanceOf(share));
		};
		auto penaltyOf = [&](int choice) {
			float yawOffset, share, pitch;
			WideChoice(choice, yawOffset, share, pitch, causalPitch);
			return std::fabs(yawOffset) * tuning.spotScorePerDegree + (1.0f - share) * 4.0f;
		};
		int best =
		    ChooseSpot(inputs, memory, choices, lookAt, cameraAt, penaltyOf, kWideSubjectRadius, tuning.wideLimits.speed,
		               decideTick, tuning);
		if (best != -1) {
			float yawOffset, share, pitch;
			WideChoice(best, yawOffset, share, pitch, causalPitch);
			memory.hasSpot = true;
			memory.spotTick = decideTick;
			memory.yaw = sideYaw + yawOffset;
			memory.pitch = pitch;
			memory.distance = distanceOf(share);
		}
	}
	// No spot far enough with a view: no wide shot (its targets invalid).
	if (!memory.hasSpot) {
		return std::vector<PlanTarget>(static_cast<size_t>((toTick - fromTick) / tuning.poseTicks + 1));
	}
	return TargetsAlong(inputs, fromTick, toTick, tuning, lookAt, heldCamera);
}

namespace {

int EnemyOf(int team) {
	return team == kTeamRed ? kTeamBlue : kTeamRed;
}

// The team capturing or contesting the point at tick: its capping team,
// else the enemy of its owner, else the team with more alive players within
// the capture radius; 0 for none.
int CapturingTeam(const PlanInputs &inputs, const ControlPointState &point, int tick) {
	if (point.cappingTeam >= kTeamRed) {
		return point.cappingTeam;
	}
	if (point.owner >= kTeamRed) {
		return EnemyOf(point.owner);
	}
	int near[2] = {0, 0};
	for (int client = 1; client <= kMaxPlayers; client++) {
		PlayerSample sample;
		if (inputs.snapshots.GetInterpolated(client, tick, sample) && sample.alive &&
		    (sample.team == kTeamRed || sample.team == kTeamBlue) &&
		    Distance(sample.origin, point.position) <= inputs.captureRadius) {
			near[sample.team - kTeamRed]++;
		}
	}
	return near[0] == near[1] ? 0 : (near[0] > near[1] ? kTeamRed : kTeamBlue);
}

// The next point beyond point in team's direction, towards the end whose
// last point the enemy holds; false on a single point, the enemy's last
// point or without such an end.
bool NextPointOf(const PlanInputs &inputs, const ControlPointState &point, int team, int tick, Vec3 &next) {
	int count = inputs.objective.PointCount();
	ControlPointState first, last, beyond;
	if (count < 2 || !inputs.objective.PointAt(0, tick, first) || !inputs.objective.PointAt(count - 1, tick, last)) {
		return false;
	}
	int enemy = EnemyOf(team);
	int direction = first.owner == enemy ? -1 : (last.owner == enemy ? 1 : 0);
	if (direction == 0 || !inputs.objective.PointAt(point.index + direction, tick, beyond)) {
		return false;
	}
	next = beyond.position;
	return true;
}

// Where the enemies of team come from: their mean place over the known
// future from tick; false without any.
bool EnemiesComeFrom(const PlanInputs &inputs, int team, int tick, Vec3 &place) {
	Vec3 sum;
	int count = 0;
	int step = std::max(1, inputs.Ticks(kEnemyStepSeconds));
	for (int at = tick; at <= inputs.lookaheadTick; at += step) {
		for (int client = 1; client <= kMaxPlayers; client++) {
			PlayerSample sample;
			if (inputs.snapshots.GetInterpolated(client, at, sample) && sample.alive &&
			    sample.team == EnemyOf(team)) {
				sum = sum + sample.origin;
				count++;
			}
		}
	}
	if (count == 0) {
		return false;
	}
	place = sum * (1.0f / static_cast<float>(count));
	return true;
}

// The team's group at tick: the eyes of the middle of its alive players
// within pointGroupRadius of the point, the point's eye level without any.
Vec3 GroupEyes(const PlanInputs &inputs, int team, Vec3 place, int tick, const PlanTuning &tuning) {
	Vec3 sum;
	int count = 0;
	for (int client = 1; client <= kMaxPlayers; client++) {
		PlayerSample sample;
		if (inputs.snapshots.GetInterpolated(client, tick, sample) && sample.alive && sample.team == team &&
		    Distance(sample.origin, place) <= tuning.pointGroupRadius) {
			sum = sum + sample.origin;
			count++;
		}
	}
	Vec3 eyes = count > 0 ? sum * (1.0f / static_cast<float>(count)) : place;
	eyes.z += kEyeHeight;
	return eyes;
}

// The way from from to aim: the free space's route around walls when there
// is one, else the straight line; as points every kRouteSampleUnits.
std::vector<Vec3> WayAhead(const PlanInputs &inputs, Vec3 from, Vec3 aim, const PlanTuning &tuning) {
	std::vector<Vec3> corners;
	if (inputs.space == nullptr || !inputs.space->Route(from, aim, inputs.world, tuning.routeMaxCells, corners)) {
		corners = {from, aim};
	}
	std::vector<Vec3> way{corners.front()};
	for (size_t index = 1; index < corners.size(); index++) {
		Vec3 leg = corners[index] - corners[index - 1];
		int steps = std::max(1, static_cast<int>(Length(leg) / kRouteSampleUnits));
		for (int step = 1; step <= steps; step++) {
			way.push_back(corners[index - 1] + leg * (static_cast<float>(step) / static_cast<float>(steps)));
		}
	}
	return way;
}

// The point of the way nearest place.
size_t NearestOnWay(const std::vector<Vec3> &way, Vec3 place) {
	size_t nearest = 0;
	for (size_t index = 1; index < way.size(); index++) {
		if (Distance(way[index], place) < Distance(way[nearest], place)) {
			nearest = index;
		}
	}
	return nearest;
}

// The point rig's camera and look at tick: pointBack behind the group
// against the way ahead and pointUp above its eyes, pulled in where a wall
// stands behind it, looking at the farthest point of the way ahead it sees
// within pointLookDistance.
PlanTarget PointTargetAt(const PlanInputs &inputs, const SceneMemory &memory, Vec3 place, int tick,
                         const PlanTuning &tuning) {
	const std::vector<Vec3> &way = memory.route;
	Vec3 group = GroupEyes(inputs, memory.team, place, tick, tuning);
	size_t from = NearestOnWay(way, group);
	size_t aheadIndex = std::min(way.size() - 1, from + static_cast<size_t>(tuning.pointBack / kRouteSampleUnits) + 1);
	Vec3 ahead = way[aheadIndex] - group;
	ahead.z = 0.0f;
	ahead = Length(ahead) > 1.0f ? Normalize(ahead) : Vec3{1.0f, 0.0f, 0.0f};
	Vec3 wanted = group - ahead * tuning.pointBack;
	wanted.z += tuning.pointUp;
	Vec3 camera = wanted;
	Vec3 clear;
	if (RigBoxFits(inputs.world, group, tuning.hull) &&
	    !RigClearPathWithHull(inputs.world, group, wanted, tuning.hull, clear)) {
		camera = clear;
	}
	Vec3 look = way[aheadIndex];
	for (size_t index = from; index < way.size(); index++) {
		if (Distance(way[index], camera) > tuning.pointLookDistance) {
			break;
		}
		if (RigClearPathWithHull(inputs.world, camera, way[index], kRigHullKeep, clear)) {
			look = way[index];
		}
	}
	PlanTarget target;
	target.valid = true;
	target.origin = camera;
	target.look = look;
	target.anchor = look;
	return target;
}

}  // namespace

std::vector<PlanTarget> PointTargets(const PlanInputs &inputs, const PlannedScene &scene, SceneMemory &memory,
                                     int fromTick, int toTick, const PlanTuning &tuning) {
	int count = (toTick - fromTick) / tuning.poseTicks + 1;
	std::vector<PlanTarget> targets(static_cast<size_t>(count));
	ControlPointState point;
	int decideTick = inputs.broadcastTick;
	if (!inputs.objective.PointAt(scene.point, decideTick, point)) {
		return targets;
	}
	if (!memory.hasSpot) {
		memory.team = CapturingTeam(inputs, point, decideTick);
		if (memory.team == 0) {
			return targets;
		}
		if (!NextPointOf(inputs, point, memory.team, decideTick, memory.spot) &&
		    !EnemiesComeFrom(inputs, memory.team, decideTick, memory.spot)) {
			memory.spot = point.position;
		}
		Vec3 eye = point.position;
		eye.z += kEyeHeight;
		Vec3 aim = memory.spot;
		aim.z += kEyeHeight;
		memory.route = WayAhead(inputs, eye, aim, tuning);
		memory.hasSpot = true;
		memory.spotTick = decideTick;
	}
	for (int index = 0; index < count; index++) {
		int tick = std::min(fromTick + index * tuning.poseTicks, inputs.lookaheadTick);
		targets[static_cast<size_t>(index)] = PointTargetAt(inputs, memory, point.position, tick, tuning);
	}
	return targets;
}

float WorldSightShare(const PlanInputs &inputs, const PlannedScene &scene, SceneMemory &memory, int fromTick,
                      int toTick, const PlanTuning &tuning) {
	std::vector<PlanTarget> targets = scene.type == PlannedRigType::Wide
	                                      ? WideTargets(inputs, memory, fromTick, toTick, tuning)
	                                      : PointTargets(inputs, scene, memory, fromTick, toTick, tuning);
	int every = std::max(1, inputs.Ticks(tuning.spotJudgeStepSeconds) / tuning.poseTicks);
	int judged = 0, seeing = 0;
	for (size_t index = 0; index < targets.size(); index += static_cast<size_t>(every)) {
		const PlanTarget &target = targets[index];
		if (!target.valid) {
			continue;
		}
		PlanPose pose;
		pose.origin = target.origin;
		pose.hasTarget = true;
		pose.targetLook = target.look;
		pose.targetAnchor = target.anchor;
		judged++;
		seeing += IsPlannedPoseUsable(pose, scene.type, inputs.world) ? 1 : 0;
	}
	return judged > 0 ? static_cast<float>(seeing) / static_cast<float>(judged) : 0.0f;
}

float WorldSpotQuality(const PlanInputs &inputs, const PlannedScene &scene, const PlanTuning &tuning) {
	SceneMemory memory;
	int tick = inputs.broadcastTick;
	int until = std::min(tick + inputs.Ticks(tuning.spotJudgeSeconds), inputs.lookaheadTick);
	float sight = WorldSightShare(inputs, scene, memory, tick, until, tuning);
	if (sight < tuning.worldMinSightShare) {
		return 0.0f;
	}
	if (scene.type == PlannedRigType::Point) {
		return sight;
	}
	int step = std::max(1, inputs.Ticks(tuning.spotJudgeStepSeconds));
	int subjects = 0, seen = 0;
	for (int at = tick; at <= until; at += step) {
		Vec3 look;
		if (!CausalLookAt(inputs.rigs, kRigWide, at, look)) {
			break;
		}
		Vec3 camera = RigOrbitPoint(look, memory.yaw, memory.pitch, memory.distance);
		bool hasView = HasWorldView(inputs.world, camera, look, tuning);
		for (const Vec3 &subject : SubjectsNear(inputs.snapshots, look, at, kWideSubjectRadius)) {
			subjects++;
			seen += hasView && Sees(inputs.world, camera, subject) ? 1 : 0;
		}
	}
	// Nobody around: the view of the place is all there is to judge.
	if (subjects == 0) {
		return sight;
	}
	return static_cast<float>(seen) / static_cast<float>(subjects);
}

}  // namespace director
