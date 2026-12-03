// Copyright 2026 ETF2L Contributors, Dave
//
// The point rig program (rig_point.inc): a moving camera for captures and the
// fights at a control point. It stands behind the team that captures the
// point (else the team pushing onto the contested point) and looks past the
// point along that team's push, on a slow arc around the point that swings to
// and fro and cranes in and out. The arc is chosen when it takes a point,
// where the walls leave the camera room along the whole path and the view is
// open; walls that come between later pull the camera in at once and let it
// out slowly, so it jumps only when they keep it too close.
//
// Every Objective_GetPoint and Objective_PointCount of the plugin read the
// live server, also in a replay; here they are the recorded state at the rig
// step's tick (Objective::PointAt and PointCount).
#include <cmath>
#include <stdexcept>
#include <string>

#include "director/rig_math.h"
#include "director/rig_programs.h"
#include "director/world.h"
#include "rig_shared.h"

namespace director {

namespace {

// Where the camera stands behind the point: far and high at the start of a
// scene, near and lower halfway through its crane period.
constexpr float kPointFarDistance = 640.0f;
constexpr float kPointNearDistance = 460.0f;
constexpr float kPointFarHeight = 300.0f;
constexpr float kPointNearHeight = 220.0f;
constexpr float kPointCranePeriodSeconds = 18.0f;
// The swing to each side of the arc's middle, and its period.
constexpr float kPointSwingDegrees = 16.0f;
constexpr float kPointSwingPeriodSeconds = 26.0f;
// The point's eye level, which the camera must see, and the look point past
// the point along the push.
constexpr float kPointEyeHeight = 48.0f;
constexpr float kPointRigLookAhead = 320.0f;
constexpr float kPointRigLookHeight = 40.0f;
// How far the look point leans towards the players around the point, and the
// push towards the enemies near it.
constexpr float kPointFightShare = 0.3f;
constexpr float kPointEnemyShare = 0.35f;
constexpr float kPointFightRadius = 1200.0f;
// The rig stays on a point this long after nobody captures it any more.
constexpr float kPointHoldSeconds = 5.0f;
// Attackers this close to a point that are this many make it the point the
// next capture is about; another point takes the rig once it has been the
// better one this long.
constexpr float kPointThreatRadius = 800.0f;
constexpr int kPointThreatPlayers = 2;
constexpr float kPointSwitchSeconds = 0.5f;
constexpr float kPointAheadOmega = 0.8f;
constexpr float kPointLookOmega = 1.5f;
constexpr float kPointReachOmega = 1.2f;
// The push the camera looks along follows the team's only while it turns
// this little from it.
constexpr float kPointPushFollowDegrees = 75.0f;
// A camera the walls keep closer to the point than this sees only the point:
// it is not usable, and its spot is given up once that lasts.
constexpr float kPointMinCameraDistance = 200.0f;
constexpr float kPointBlockedSeconds = 1.0f;
// A spot is good when the walls leave its camera this far from the point and
// this share of its view runs this share of the way to the look point free.
constexpr float kPointGoodDistance = 300.0f;
constexpr float kPointGoodOpenness = 0.7f;
constexpr int kPointMaxOpenTests = 10;
constexpr float kPointOpenDepthShare = 0.7f;
// A surface whose normal points up this much is floor.
constexpr float kPointFloorNormalZ = 0.7f;
// A view that turned to a wall close by is not usable: its openness is
// measured this often and must stay above this.
constexpr float kPointOpennessSeconds = 0.25f;
constexpr float kPointMinOpenness = 0.5f;
// The penalties of the arc's middle: a yaw of this many degrees off straight
// behind the push, a whole share less distance or height, a narrow swing.
constexpr float kPointSpotYawPenalty = 30.0f;
constexpr float kPointSpotDistancePenalty = 4.0f;
constexpr float kPointSpotHeightPenalty = 2.0f;
constexpr float kPointSpotNarrowPenalty = 1.0f;

// Pow(value, 2.0) of SourceMod: the float square.
float SquareOf(float value) { return std::pow(value, 2.0f); }

// SquareRoot(Pow(dx, 2.0) + Pow(dy, 2.0)).
float FlatDistance(Vec3 from, Vec3 to) {
	return std::sqrt(SquareOf(to.x - from.x) + SquareOf(to.y - from.y));
}

// The camera at a share of the swing (-1 to 1) and of the crane (0 far, 1
// near) of its arc, which stays where the scene put it in the world: the
// camera pans after the push instead of orbiting with it.
Vec3 PathOriginAt(const RigState &rig, Vec3 eye, float swing, float crane) {
	float yaw = rig.pathYaw + swing * rig.pathSwing * kPointSwingDegrees;
	float distance = (kPointFarDistance + (kPointNearDistance - kPointFarDistance) * crane) * rig.pathScale;
	float height = (kPointFarHeight + (kPointNearHeight - kPointFarHeight) * crane) * rig.pathHeight;

	Vec3 origin;
	origin.x = eye.x + Cosine(PawnDegToRad(yaw)) * distance;
	origin.y = eye.y + Sine(PawnDegToRad(yaw)) * distance;
	origin.z = eye.z - kPointEyeHeight + height;
	return origin;
}

// Where the path puts the camera seconds into its scene: the swing runs from
// the arc's middle to one side and back, the crane from far to near and back.
Vec3 PathOrigin(const RigState &rig, Vec3 eye, float seconds) {
	float swing = rig.arcSign * Sine(2.0f * kFloatPi * seconds / kPointSwingPeriodSeconds);
	float crane = 0.5f - 0.5f * Cosine(2.0f * kFloatPi * seconds / kPointCranePeriodSeconds);
	return PathOriginAt(rig, eye, swing, crane);
}

// True if a ray of the view runs from camera to end without hitting a wall
// or ceiling; the floor below the action counts as open.
bool IsViewRayOpen(Vec3 camera, Vec3 end, const World &world) {
	Trace trace = world.TraceRay(camera, end, Mask::SolidBrushOnly);
	if (!trace.hit) {
		return true;
	}
	return trace.normal.z >= kPointFloorNormalZ;
}

float ViewOpenness(Vec3 camera, Vec3 look, const World &world) {
	static const float yawOffsets[] = {-42.0f, -21.0f, 0.0f, 21.0f, 42.0f};
	constexpr int yawCount = sizeof(yawOffsets) / sizeof(yawOffsets[0]);
	static const float pitchOffsets[] = {-14.0f, 0.0f, 14.0f};
	constexpr int pitchCount = sizeof(pitchOffsets) / sizeof(pitchOffsets[0]);

	Vec3 toLook = look - camera;
	float depth = Length(toLook) * kPointOpenDepthShare;
	float anglePitch, angleYaw;
	AnglesOf(toLook, anglePitch, angleYaw);

	int free = 0;
	for (int yaw = 0; yaw < yawCount; yaw++) {
		for (int pitch = 0; pitch < pitchCount; pitch++) {
			Vec3 direction = Forward(anglePitch + pitchOffsets[pitch], angleYaw + yawOffsets[yaw]);
			Vec3 end;
			for (int axis = 0; axis < 3; axis++) {
				end[axis] = camera[axis] + direction[axis] * depth;
			}
			if (IsViewRayOpen(camera, end, world)) {
				free++;
			}
		}
	}

	return static_cast<float>(free) / static_cast<float>(yawCount * pitchCount);
}

// How open the view from the path is, 0 to 1: the least share, at the
// middle and both ends of the swing and far and near on the crane, of rays
// across the picture from the camera where the walls leave it.
float PathOpenness(const RigState &rig, Vec3 eye, const World &world) {
	static const float swingShares[] = {0.0f, 1.0f, -1.0f, 0.0f};
	static const float craneShares[] = {0.0f, 0.5f, 0.5f, 1.0f};
	constexpr int placeCount = sizeof(swingShares) / sizeof(swingShares[0]);
	float least = 1.0f;
	for (int place = 0; place < placeCount; place++) {
		Vec3 origin = PathOriginAt(rig, eye, swingShares[place], craneShares[place]);
		Vec3 camera;
		RigClearPathWithHull(world, eye, origin, kRigHullChoose, camera);
		float open = ViewOpenness(camera, rig.look, world);
		if (open < least) {
			least = open;
		}
	}
	return least;
}

// The least flat distance from the point the walls leave the camera at both
// ends of its swing and in the middle, far and near, with room around the
// view; 0 when the camera there does not see the look point.
float PathReach(const RigState &rig, Vec3 eye, const World &world) {
	static const float swingShares[] = {0.0f, 1.0f, -1.0f};
	constexpr int swingCount = sizeof(swingShares) / sizeof(swingShares[0]);
	static const float craneShares[] = {0.0f, 1.0f};
	constexpr int craneCount = sizeof(craneShares) / sizeof(craneShares[0]);

	float least = -1.0f;
	Vec3 clear;
	for (int swing = 0; swing < swingCount; swing++) {
		for (int crane = 0; crane < craneCount; crane++) {
			Vec3 origin = PathOriginAt(rig, eye, swingShares[swing], craneShares[crane]);
			RigClearPathWithHull(world, eye, origin, kRigHullChoose, clear);
			float reach = FlatDistance(eye, clear);
			if (least < 0.0f || reach < least) {
				least = reach;
			}
		}
	}

	Vec3 middle = PathOriginAt(rig, eye, 0.0f, 0.0f);
	RigClearPathWithHull(world, eye, middle, kRigHullChoose, clear);
	Vec3 seen;
	return RigClearPathWithHull(world, clear, rig.look, kRigHullKeep, seen) ? least : 0.0f;
}

// Moves the camera to where its path is now, pulled in towards the point by
// walls at once and let out slowly. Returns false once the walls have kept it
// too close for too long on a spot that had room, so that a new spot is due;
// a point without a roomy spot keeps the one it has, unusable when too close.
bool PlaceOnPath(RigState &rig, Vec3 eye, float dt, const World &world) {
	Vec3 desired = PathOrigin(rig, eye, rig.sceneSeconds);
	Vec3 clear;
	RigClearPath(world, eye, desired, clear);
	float reach = RigShareOfPath(eye, desired, clear);
	if (reach < rig.reach) {
		rig.reach = reach;
		rig.reachRate = 0.0f;
	} else {
		RigSpring(rig.reach, rig.reachRate, reach, kPointReachOmega, dt);
	}
	rig.origin = RigLerp(eye, desired, rig.reach);

	bool tooClose = FlatDistance(eye, rig.origin) < kPointMinCameraDistance;
	rig.blockedSeconds = tooClose ? rig.blockedSeconds + dt : 0.0f;
	return !rig.spotIsRoomy || rig.blockedSeconds <= kPointBlockedSeconds;
}

// The normalized flat direction from from to to. Returns false when they
// stand above each other; direction receives the flat difference then.
bool FlatDirection(Vec3 from, Vec3 to, Vec3 &direction) {
	direction.x = to.x - from.x;
	direction.y = to.y - from.y;
	direction.z = 0.0f;
	if (Length(direction) < 1.0f) {
		return false;
	}
	direction = NativeNormalizeVector(direction);
	return true;
}

// The flat direction from point to the nearest other point that team does
// not own at tick. Returns false when there is none.
bool NextPointDirection(const Objective &objectiveStore, int tick, int point, int team, Vec3 position,
                        Vec3 &direction) {
	ObjectiveSample objective;
	if (!objectiveStore.GetAt(tick, objective)) {
		return false;
	}

	int count = objectiveStore.PointCount();
	float nearest = -1.0f;
	for (int index = 0; index < count && index < kMaxControlPoints; index++) {
		ControlPointState other;
		if (index == point || objective.owners[index] == team || !objectiveStore.PointAt(index, tick, other)) {
			continue;
		}

		float distance = Distance(position, other.position);
		if (nearest < 0.0f || distance < nearest) {
			nearest = distance;
			FlatDirection(position, other.position, direction);
		}
	}

	return nearest >= 0.0f;
}

// The point being captured: the contested one when it is, else the first.
int CapturedPoint(const ObjectiveSample &objective) {
	int contested = objective.contestedPoint;
	if (contested != kNoPoint && contested < kMaxControlPoints && objective.cappingTeams[contested] != 0) {
		return contested;
	}

	for (int index = 0; index < kMaxControlPoints; index++) {
		if (objective.cappingTeams[index] != 0) {
			return index;
		}
	}

	return kNoPoint;
}

}  // namespace

// OrderSpots: every yaw with every share of distance, height and swing,
// sorted by their penalty.
RigPrograms::RigPrograms() {
	static const float yaws[] = {0.0f, 20.0f, -20.0f, 40.0f, -40.0f, 60.0f, -60.0f, 90.0f, -90.0f};
	constexpr int yawCount = sizeof(yaws) / sizeof(yaws[0]);
	static const float distances[] = {1.0f, 0.75f, 0.55f};
	constexpr int distanceCount = sizeof(distances) / sizeof(distances[0]);
	static const float heights[] = {1.0f, 0.6f, 0.3f};
	constexpr int heightCount = sizeof(heights) / sizeof(heights[0]);
	static const float swings[] = {1.0f, 0.35f};
	static_assert(yawCount * distanceCount * heightCount * 2 == kPointSpotCount, "one spot per combination");

	float penalties[kPointSpotCount] = {};
	for (int spot = 0; spot < kPointSpotCount; spot++) {
		int yaw = spot % yawCount;
		int distance = (spot / yawCount) % distanceCount;
		int height = (spot / (yawCount * distanceCount)) % heightCount;
		int swing = spot / (yawCount * distanceCount * heightCount);
		float penalty = std::fabs(yaws[yaw]) / kPointSpotYawPenalty +
		                (1.0f - distances[distance]) * kPointSpotDistancePenalty +
		                (1.0f - heights[height]) * kPointSpotHeightPenalty +
		                (swing == 0 ? 0.0f : kPointSpotNarrowPenalty);

		// Insertion into the sorted part; equal penalties keep their order.
		int at = spot;
		while (at > 0 && penalties[at - 1] > penalty) {
			penalties[at] = penalties[at - 1];
			spots_[static_cast<size_t>(at)] = spots_[static_cast<size_t>(at - 1)];
			at--;
		}
		penalties[at] = penalty;
		spots_[static_cast<size_t>(at)] = PointSpot{yaws[yaw], distances[distance], heights[height], swings[swing]};
	}
}

void RigPrograms::StepPoint(RigState &rig, const RigInputs &inputs, int tick, float dt) {
	const World &world = inputs.world;
	ReadStepPlayers(inputs.snapshots, tick);
	int point = kNoPoint;
	int team = 0;
	ControlPointState state;
	if (!FindPointSubject(rig, inputs, tick, dt, point, team) || !inputs.objective.PointAt(point, tick, state)) {
		rig.running = false;
		return;
	}

	Vec3 eye = state.position;
	eye.z += kPointEyeHeight;
	float pushYaw = PushYaw(inputs, tick, point, team, state.position);

	if (!rig.running || point != rig.point) {
		RigJump cause = rig.running ? RigJump::NewScene : RigJump::Start;
		StartPointScene(rig, tick, point, team, state.position, eye, pushYaw, cause, world);
	} else {
		rig.team = team;
		rig.sceneSeconds += dt;
		float drift = std::fabs(RigAngleDifference(pushYaw, rig.sideYaw));
		float followed = drift <= kPointPushFollowDegrees ? pushYaw : rig.sideYaw;
		RigSpringAngle(rig.sideYaw, rig.sideYawRate, followed, kPointAheadOmega, dt);
	}

	Vec3 wantedLook;
	PointLook(tick, state.position, rig.sideYaw, eye, world, wantedLook);
	for (int axis = 0; axis < 3; axis++) {
		RigSpring(rig.look[axis], rig.lookVelocity[axis], wantedLook[axis], kPointLookOmega, dt);
	}

	if (!PlaceOnPath(rig, eye, dt, world)) {
		StartPointScene(rig, tick, point, team, state.position, eye, pushYaw, RigJump::Blocked, world);
		PlaceOnPath(rig, eye, 0.0f, world);
	}

	rig.searchSeconds += dt;
	if (rig.searchSeconds >= kPointOpennessSeconds) {
		rig.searchSeconds = 0.0f;
		rig.openness = ViewOpenness(rig.origin, rig.look, world);
	}

	bool farEnough = FlatDistance(eye, rig.origin) >= kPointMinCameraDistance;
	Vec3 seen;
	rig.usable = farEnough && rig.openness >= kPointMinOpenness &&
	             RigClearPathWithHull(world, rig.origin, eye, kRigHullKeep, seen);
}

// Takes a point for a new scene: the push it looks along, the look point and
// the middle of the arc, the clear spot nearest straight behind the push.
void RigPrograms::StartPointScene(RigState &rig, int tick, int point, int team, Vec3 position, Vec3 eye,
                                  float pushYaw, RigJump cause, const World &world) const {
	rig.running = true;
	rig.jumped = true;
	rig.jumpCause = cause;
	rig.point = point;
	rig.team = team;
	rig.sceneSeconds = 0.0f;
	rig.blockedSeconds = 0.0f;
	rig.sideYaw = pushYaw;
	rig.sideYawRate = 0.0f;
	rig.reach = 1.0f;
	rig.reachRate = 0.0f;
	// The view's openness is measured in this step, from the new spot.
	rig.searchSeconds = kPointOpennessSeconds;
	rig.arcSign = (point % 2) == 0 ? 1.0f : -1.0f;
	PointLook(tick, position, pushYaw, eye, world, rig.look);
	rig.lookVelocity = Vec3{};
	ChoosePathSpot(rig, eye, world);
}

// The arc's middle and scales for a new scene: the first spot in order of
// preference whose whole swing and crane keep the camera at least
// POINT_GOOD_DISTANCE from the point where the walls pull it in, with an open
// view; else the roomy spot with the most open view, of the first
// POINT_MAX_OPEN_TESTS roomy ones; else the roomiest.
void RigPrograms::ChoosePathSpot(RigState &rig, Vec3 eye, const World &world) const {
	int fallback = 0;
	float fallbackOpenness = -1.0f;
	float fallbackReach = -1.0f;
	int openTests = 0;
	for (int spot = 0; spot < kPointSpotCount && openTests < kPointMaxOpenTests; spot++) {
		SetPathSpot(rig, spot);
		float reach = PathReach(rig, eye, world);
		bool roomy = reach >= kPointGoodDistance;
		float openness = 0.0f;
		if (roomy) {
			openness = PathOpenness(rig, eye, world);
			openTests++;
		}
		if (roomy && openness >= kPointGoodOpenness) {
			rig.spotIsRoomy = true;
			return;
		}

		bool better = roomy ? openness > fallbackOpenness : fallbackOpenness < 0.0f && reach > fallbackReach;
		if (better) {
			fallback = spot;
			fallbackOpenness = roomy ? openness : -1.0f;
			fallbackReach = reach;
		}
	}

	SetPathSpot(rig, fallback);
	rig.spotIsRoomy = fallbackOpenness >= 0.0f;
}

void RigPrograms::SetPathSpot(RigState &rig, int spot) const {
	const PointSpot &chosen = spots_[static_cast<size_t>(spot)];
	rig.pathYaw = rig.sideYaw + 180.0f + chosen.yaw;
	rig.pathScale = chosen.distance;
	rig.pathHeight = chosen.height;
	rig.pathSwing = chosen.swing;
}

// Where the camera looks: past the point along the push, leaning towards the
// players around the point, never behind a wall seen from the point.
void RigPrograms::PointLook(int tick, Vec3 position, float pushYaw, Vec3 eye, const World &world, Vec3 &look) const {
	look.x = position.x + Cosine(PawnDegToRad(pushYaw)) * kPointRigLookAhead;
	look.y = position.y + Sine(PawnDegToRad(pushYaw)) * kPointRigLookAhead;
	look.z = position.z + kPointRigLookHeight;

	Vec3 fight;
	if (PlayersCentroidNear(tick, position, 0, fight) > 0) {
		fight.z += kPointRigLookHeight;
		look = RigLerp(look, fight, kPointFightShare);
	}

	Vec3 visible;
	if (!RigClearPathWithHull(world, eye, look, kRigHullChoose, visible)) {
		look = visible;
	}
}

// The yaw of the push of team over point: towards the next point the team
// attacks from there, leaning towards the enemies near the point; towards
// the enemies alone when no point lies ahead (KOTH, a last point), and on
// from the team through the point when nobody is near.
float RigPrograms::PushYaw(const RigInputs &inputs, int tick, int point, int team, Vec3 position) const {
	Vec3 push;
	bool hasPush = NextPointDirection(inputs.objective, tick, point, team, position, push);

	int enemyTeam = team == kTeamRed ? kTeamBlue : kTeamRed;
	Vec3 enemies;
	if (PlayersCentroidNear(tick, position, enemyTeam, enemies) > 0) {
		Vec3 towardEnemies;
		if (FlatDirection(position, enemies, towardEnemies)) {
			float share = hasPush ? kPointEnemyShare : 1.0f;
			for (int axis = 0; axis < 2; axis++) {
				push[axis] = push[axis] * (1.0f - share) + towardEnemies[axis] * share;
			}
			hasPush = true;
		}
	}

	Vec3 own;
	if (!hasPush && PlayersCentroidNear(tick, position, team, own) > 0 && FlatDirection(own, position, push)) {
		hasPush = true;
	}

	if (!hasPush || (push.x == 0.0f && push.y == 0.0f)) {
		return 0.0f;
	}
	return ArcTangent2(push.y, push.x) * 180.0f / kFloatPi;
}

// The point the rig frames and the team whose push it follows: a point being
// captured with its capturing team; for a while after a capture ends the
// captured point; else the point attackers close in on, else the contested
// point. A new point is taken only once it has stayed the better one for a
// moment. Returns false without a point to frame.
bool RigPrograms::FindPointSubject(RigState &rig, const RigInputs &inputs, int tick, float dt, int &point,
                                   int &team) const {
	ObjectiveSample objective;
	if (!inputs.objective.GetAt(tick, objective)) {
		return false;
	}

	int captured = CapturedPoint(objective);
	if (captured != kNoPoint) {
		rig.holdSeconds = 0.0f;
		rig.betterSeconds = 0.0f;
		point = captured;
		team = objective.cappingTeams[captured];
		return true;
	}

	rig.holdSeconds += dt;
	int candidateTeam = 0;
	int candidate = ThreatenedPoint(inputs, tick, objective, rig, candidateTeam);
	if (candidate == kNoPoint) {
		candidate = objective.contestedPoint;
		candidateTeam = 0;
	}

	bool keeps = rig.running && candidate != rig.point &&
	             (candidate == kNoPoint || rig.holdSeconds < kPointHoldSeconds ||
	              rig.betterSeconds + dt < kPointSwitchSeconds);
	if (keeps) {
		rig.betterSeconds = candidate == kNoPoint ? 0.0f : rig.betterSeconds + dt;
		point = rig.point;
		team = rig.team;
		return true;
	}

	rig.betterSeconds = 0.0f;
	if (candidate == kNoPoint) {
		return false;
	}

	point = candidate;
	if (rig.running && rig.point == point) {
		team = rig.team;
	} else {
		team = candidateTeam != 0 ? candidateTeam : PushingTeam(inputs, tick, point, objective);
	}
	return true;
}

// The point with the most attackers near it, at least POINT_THREAT_PLAYERS of
// a team that does not own it; team receives theirs. Ties go to the point the
// rig frames, then to the contested point. kNoPoint when none is threatened.
int RigPrograms::ThreatenedPoint(const RigInputs &inputs, int tick, const ObjectiveSample &objective,
                                 const RigState &rig, int &team) const {
	int best = kNoPoint;
	int bestCount = kPointThreatPlayers - 1;
	team = 0;
	int count = inputs.objective.PointCount();
	for (int index = 0; index < count && index < kMaxControlPoints; index++) {
		ControlPointState state;
		if (!inputs.objective.PointAt(index, tick, state)) {
			continue;
		}

		for (int attackers = kTeamRed; attackers <= kTeamBlue; attackers++) {
			if (objective.owners[index] == attackers) {
				continue;
			}

			Vec3 centroid;
			int near = PlayersCentroidWithin(tick, state.position, attackers, kPointThreatRadius, centroid);
			bool preferred = index == (rig.running ? rig.point : objective.contestedPoint);
			if (near > bestCount || (near == bestCount && best != kNoPoint && preferred)) {
				best = index;
				bestCount = near;
				team = attackers;
			}
		}
	}

	return best;
}

// The team with more players near the point, else the one not owning it
// (RED on a neutral point).
int RigPrograms::PushingTeam(const RigInputs &inputs, int tick, int point, const ObjectiveSample &objective) const {
	ControlPointState state;
	if (inputs.objective.PointAt(point, tick, state)) {
		Vec3 centroid;
		int red = PlayersCentroidNear(tick, state.position, kTeamRed, centroid);
		int blue = PlayersCentroidNear(tick, state.position, kTeamBlue, centroid);
		if (red != blue) {
			return red > blue ? kTeamRed : kTeamBlue;
		}
	}

	bool redOwnsIt = OwnerOf(objective, point) == kTeamRed;
	return redOwnsIt ? kTeamBlue : kTeamRed;
}

void RigPrograms::ReadStepPlayers(const Snapshots &snapshots, int tick) {
	stepPlayersTick_ = tick;
	stepPlayers_ = CollectAlivePlayers(snapshots, tick);
}

// The centroid of the alive players of team (0 for both) within the fight
// radius of position at tick. Returns their count.
int RigPrograms::PlayersCentroidNear(int tick, Vec3 position, int team, Vec3 &centroid) const {
	return PlayersCentroidWithin(tick, position, team, kPointFightRadius, centroid);
}

// The centroid of the alive players of team (0 for both) within radius of
// position, of those the step read. Returns their count.
int RigPrograms::PlayersCentroidWithin(int tick, Vec3 position, int team, float radius, Vec3 &centroid) const {
	if (tick != stepPlayersTick_) {
		throw std::logic_error("point rig players read for tick " + std::to_string(stepPlayersTick_) +
		                       ", asked for " + std::to_string(tick));
	}

	centroid = Vec3{};
	int count = 0;
	for (int index = 0; index < stepPlayers_.count; index++) {
		Vec3 origin = stepPlayers_.positions[static_cast<size_t>(index)];
		if ((team != 0 && stepPlayers_.teams[static_cast<size_t>(index)] != team) ||
		    Distance(origin, position) > radius) {
			continue;
		}

		centroid = centroid + origin;
		count++;
	}

	if (count > 0) {
		centroid = centroid * (1.0f / static_cast<float>(count));
	}
	return count;
}

}  // namespace director
