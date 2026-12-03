// Copyright 2026 ETF2L Contributors, Dave
//
// The planned rig on air: its targets per rig type, the plan from the last
// sent pose, and how long a planned rig can take a shot.
#include "director/planned_rigs.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>

#include "director/candidates.h"
#include "director/rig_math.h"
#include "director/world.h"

namespace director {

namespace {

float SmoothSecondsOf(PlannedRigType type, const PlanTuning &tuning) {
	switch (type) {
		case PlannedRigType::Follow: return tuning.followSmoothSeconds;
		case PlannedRigType::Wide: return tuning.wideSmoothSeconds;
		case PlannedRigType::Point: return tuning.pointSmoothSeconds;
		case PlannedRigType::Rollout: return tuning.rolloutSmoothSeconds;
		case PlannedRigType::Jump: return tuning.jumpSmoothSeconds;
		case PlannedRigType::Push: return tuning.pushSmoothSeconds;
	}
	return 0.0f;
}

const PlanLimits &LimitsOf(PlannedRigType type, const PlanTuning &tuning) {
	switch (type) {
		case PlannedRigType::Follow: return tuning.followLimits;
		case PlannedRigType::Wide: return tuning.wideLimits;
		case PlannedRigType::Point: return tuning.pointLimits;
		case PlannedRigType::Rollout: return tuning.rolloutLimits;
		case PlannedRigType::Jump: return tuning.jumpLimits;
		case PlannedRigType::Push: return tuning.pushLimits;
	}
	return tuning.followLimits;
}

std::vector<PlanTarget> RawSceneTargets(const PlanInputs &inputs, const PlannedScene &scene, SceneMemory &memory,
                                        int fromTick, int toTick, const PlanTuning &tuning) {
	switch (scene.type) {
		case PlannedRigType::Follow: return FollowTargets(inputs, scene, fromTick, toTick, tuning);
		case PlannedRigType::Wide: return WideTargets(inputs, memory, fromTick, toTick, tuning);
		case PlannedRigType::Point: return PointTargets(inputs, scene, memory, fromTick, toTick, tuning);
		case PlannedRigType::Rollout: return RolloutTargets(inputs, scene, fromTick, toTick, tuning);
		case PlannedRigType::Jump: return JumpTargets(inputs, scene, memory, fromTick, toTick, tuning);
		case PlannedRigType::Push: return PushTargets(inputs, scene, memory, fromTick, toTick, tuning);
	}
	return std::vector<PlanTarget>(static_cast<size_t>((toTick - fromTick) / tuning.poseTicks + 1));
}

// The follow rig can show its subject while they are there and alive, and
// for a while on the body after their death.
int FollowSteadyUntil(const PlanInputs &inputs, const PlannedScene &scene, int fromTick, int toTick,
                      const PlanTuning &tuning) {
	int afterDeath = inputs.Ticks(tuning.followUsableAfterDeathSeconds);
	RigSubject subject = ReadRecordedSubject(inputs.snapshots, scene.subject, fromTick);
	if (!subject.present) {
		return 0;
	}
	if (!subject.alive) {
		// On the body until afterDeath past the death.
		for (int tick = fromTick - tuning.poseTicks; tick >= fromTick - afterDeath; tick -= tuning.poseTicks) {
			if (ReadRecordedSubject(inputs.snapshots, scene.subject, tick).alive) {
				int until = std::min(toTick, tick + afterDeath);
				return until > fromTick ? until : 0;
			}
		}
		return 0;
	}
	int deathTick = inputs.snapshots.FirstDeathBetween(scene.subject, fromTick, toTick);
	if (deathTick == 0) {
		return toTick;
	}
	return std::min(toTick, deathTick + afterDeath);
}

uint32_t BitsOf(float value) {
	uint32_t bits = 0;
	std::memcpy(&bits, &value, sizeof(bits));
	return bits;
}

// The tuning, once its cost limits are positive.
const PlanTuning &CheckedCostTuning(const PlanTuning &tuning) {
	if (tuning.stepTraceBudget <= 0 || tuning.stepRouteCells <= 0 || tuning.traceMemoCapacity <= 0) {
		throw std::invalid_argument("the planned rigs' step trace budget (" + std::to_string(tuning.stepTraceBudget) +
		                            "), step route cells (" + std::to_string(tuning.stepRouteCells) +
		                            ") and trace memo capacity (" + std::to_string(tuning.traceMemoCapacity) +
		                            ") must be positive");
	}
	return tuning;
}

}  // namespace

int PlanInputs::Ticks(float seconds) const {
	return SecondsToTicks(seconds, tickInterval);
}

std::vector<PlanTarget> SceneTargets(const PlanInputs &inputs, const PlannedScene &scene, SceneMemory &memory,
                                     int fromTick, int toTick, const PlanTuning &tuning) {
	int poseTicks = tuning.poseTicks;
	float poseSeconds = static_cast<float>(poseTicks) * inputs.tickInterval;
	int halfWindow = RoundToNearest(SmoothSecondsOf(scene.type, tuning) * 0.5f / poseSeconds);
	int count = (toTick - fromTick) / poseTicks + 1;

	std::vector<PlanTarget> padded = RawSceneTargets(inputs, scene, memory, fromTick - halfWindow * poseTicks,
	                                                 fromTick + (count - 1 + halfWindow) * poseTicks, tuning);
	size_t paddedCount = static_cast<size_t>(count + 2 * halfWindow);
	if (padded.size() != paddedCount) {
		throw std::logic_error("the targets of planned rig " + std::to_string(PlannedRigIndex(scene.type)) + ": " +
		                       std::to_string(padded.size()) + " for " + std::to_string(paddedCount) + " pose ticks");
	}
	std::vector<PlanTarget> smoothed = SmoothTargets(padded, halfWindow);
	std::vector<PlanTarget> targets(smoothed.begin() + halfWindow, smoothed.begin() + halfWindow + count);
	return targets;
}

bool IsPlannedPoseUsable(const PlanPose &pose, PlannedRigType type, const World &world) {
	if (!pose.hasTarget) {
		return false;
	}
	if (type == PlannedRigType::Follow) {
		return Distance(pose.origin, pose.targetAnchor) >= kFollowMinClearance;
	}
	Vec3 seen;
	return RigClearPathWithHull(world, pose.targetLook, pose.origin, kRigHullKeep, seen);
}

bool CausalLookAt(const Rigs &rigs, int rig, int tick, Vec3 &look) {
	RigSample before;
	if (!rigs.GetAt(rig, tick, before)) {
		return false;
	}
	look = before.look;
	RigSample after;
	if (before.tick == tick || !rigs.GetAfter(rig, tick, after) || after.jumped) {
		return true;
	}
	float share = static_cast<float>(tick - before.tick) / static_cast<float>(after.tick - before.tick);
	look = RigLerp(before.look, after.look, share);
	return true;
}

float RoomAroundCamera(Vec3 position, const World &world, float distance) {
	static const Vec3 directions[] = {{0.0f, 0.0f, 1.0f},  {1.0f, 0.0f, 0.0f},  {-1.0f, 0.0f, 0.0f},
	                                  {0.0f, 1.0f, 0.0f},  {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f, -1.0f}};
	float free = 0.0f;
	for (const Vec3 &direction : directions) {
		Vec3 reached;
		RigClearPath(world, position, position + direction * distance, reached);
		free += Distance(position, reached) / distance;
	}
	return free / static_cast<float>(sizeof(directions) / sizeof(directions[0]));
}

namespace {

// The rays across a camera's view from camera towards look (90 degrees
// wide, 16:9), up to length, one at a time: what each meets, a wall, beam or
// prop (floors do not count) within nearLength, further, or nothing.
class ViewRays {
public:
	static constexpr int kCount = 35;

	ViewRays(Vec3 camera, Vec3 look, float length, float nearLength)
	    : camera_(camera), length_(length), nearLength_(nearLength) {
		AnglesOf(look - camera, pitch_, yaw_);
	}

	// 2 for a hit within nearLength, 1 for one further, 0 for none (the
	// rays by pitch, then by yaw).
	int Weight(int ray, const World &world) const {
		// Half the horizontal and vertical field of view.
		static const float yaws[] = {-40.0f, -26.0f, -13.0f, 0.0f, 13.0f, 26.0f, 40.0f};
		static const float pitches[] = {-22.0f, -11.0f, 0.0f, 11.0f, 22.0f};
		static_assert(sizeof(yaws) / sizeof(yaws[0]) * sizeof(pitches) / sizeof(pitches[0]) == kCount,
		              "the view's rays");
		// A surface facing up this much is a floor.
		constexpr float kFloorNormalZ = 0.7f;
		constexpr int kYawCount = static_cast<int>(sizeof(yaws) / sizeof(yaws[0]));
		Vec3 direction = Forward(pitch_ + pitches[ray / kYawCount], yaw_ + yaws[ray % kYawCount]);
		Trace trace = world.TraceRay(camera_, camera_ + direction * length_, Mask::Visible);
		if (!trace.hit || trace.normal.z > kFloorNormalZ) {
			return 0;
		}
		return trace.fraction * length_ < nearLength_ ? 2 : 1;
	}

private:
	Vec3 camera_;
	float length_;
	float nearLength_;
	float pitch_ = 0.0f;
	float yaw_ = 0.0f;
};

ViewRays SpotViewRays(Vec3 camera, Vec3 look, const PlanTuning &tuning) {
	float distance = Distance(camera, look);
	return ViewRays(camera, look, distance + tuning.spotBackgroundDistance, distance * tuning.spotForegroundShare);
}

// The mean SpotViewCoverage of the views whose ray weights add up to sums:
// each view's share in the order given, then their mean, as
// SpotViewCoverage and its callers compute them.
float MeanCoverageOf(const std::vector<int> &sums) {
	float total = 0.0f;
	for (int sum : sums) {
		total += static_cast<float>(sum) / static_cast<float>(2 * ViewRays::kCount);
	}
	return total / static_cast<float>(sums.size());
}

}  // namespace

float ViewCoverage(Vec3 camera, Vec3 look, const World &world, float distance) {
	ViewRays rays(camera, look, distance, distance);
	int hits = 0;
	for (int ray = 0; ray < ViewRays::kCount; ray++) {
		hits += rays.Weight(ray, world) > 0 ? 1 : 0;
	}
	return static_cast<float>(hits) / static_cast<float>(ViewRays::kCount);
}

bool HasWorldView(const World &world, Vec3 camera, Vec3 look, const PlanTuning &tuning) {
	Vec3 clear;
	if (RigBoxFits(world, look, tuning.hull)) {
		return RigClearPathWithHull(world, look, camera, tuning.hull, clear);
	}
	if (!RigBoxFits(world, camera, tuning.hull) || world.TraceRay(camera, look, Mask::Visible).hit) {
		return false;
	}
	RigClearPathWithHull(world, camera, look, tuning.hull, clear);
	return RigShareOfPath(camera, look, clear) >= tuning.worldMinReach;
}

float SpotViewCoverage(Vec3 camera, Vec3 look, const World &world, const PlanTuning &tuning) {
	ViewRays rays = SpotViewRays(camera, look, tuning);
	int sum = 0;
	for (int ray = 0; ray < ViewRays::kCount; ray++) {
		sum += rays.Weight(ray, world);
	}
	return MeanCoverageOf({sum});
}

bool IsViewOpen(Vec3 camera, const std::vector<Vec3> &looks, const World &world, const PlanTuning &tuning) {
	if (looks.empty()) {
		throw std::invalid_argument("a view's openness needs a look point");
	}
	// sums[k] so far; the rays not cast yet weigh 0 at the least, 2 at most.
	std::vector<int> sums(looks.size(), 0);
	std::vector<int> most(looks.size(), 2 * ViewRays::kCount);
	for (size_t view = 0; view < looks.size(); view++) {
		ViewRays rays = SpotViewRays(camera, looks[view], tuning);
		most[view] = 0;
		for (int ray = 0; ray < ViewRays::kCount; ray++) {
			int weight = rays.Weight(ray, world);
			sums[view] += weight;
			most[view] = sums[view] + 2 * (ViewRays::kCount - 1 - ray);
			// The coverage only grows with more hits: once even no more hits
			// close the view, or even all open it, the rest cannot change it.
			if (MeanCoverageOf(sums) > tuning.spotMaxCovered) {
				return false;
			}
			if (MeanCoverageOf(most) <= tuning.spotMaxCovered) {
				return true;
			}
		}
	}
	return MeanCoverageOf(sums) <= tuning.spotMaxCovered;
}

PlannedRigs::PlannedRigs(const PlanTuning &tuning)
    : tuning_(CheckedCostTuning(tuning)),
      space_(tuning.gridCell, tuning.hull, tuning.gridCoarseFactor),
      traces_(static_cast<size_t>(tuning.traceMemoCapacity)) {}

void PlannedRigs::BeginStep(const World &world, int broadcastTick) {
	traces_.BeginStep(world, broadcastTick, tuning_.stepTraceBudget);
}

const World &PlannedRigs::PlanWorld(const World &world) const {
	return traces_.IsBoundTo(world) ? static_cast<const World &>(traces_) : world;
}

const TraceMemo *PlannedRigs::Traces(const World &world) const {
	return traces_.IsBoundTo(world) ? &traces_ : nullptr;
}

PlannedRigs::JumpKey PlannedRigs::JumpKeyOf(const PlanInputs &inputs, const PlannedScene &scene) {
	return JumpKey{scene.subject,        scene.startTick,       scene.endTick,         scene.eventTick,
	               scene.target,         BitsOf(scene.place.x), BitsOf(scene.place.y), BitsOf(scene.place.z),
	               BitsOf(inputs.tickInterval)};
}

JumpCamera PlannedRigs::JumpCameraOf(const PlanInputs &inputs, const PlannedScene &scene) {
	if (!IsJumpArcKnown(inputs, scene)) {
		return ChooseJumpCamera(inputs, scene, tuning_);
	}
	JumpKey key = JumpKeyOf(inputs, scene);
	auto known = jumpCameras_.find(key);
	if (known != jumpCameras_.end()) {
		return known->second;
	}
	JumpCamera camera = ChooseJumpCamera(inputs, scene, tuning_);
	// A choice that reached the step's budget may have judged only some spots.
	if (!inputs.IsBudgetSpent()) {
		jumpCameras_.emplace(key, camera);
	}
	return camera;
}

float PlannedRigs::JumpSeenShare(const PlanInputs &inputs, const PlannedScene &scene) {
	std::pair<int, int> key{scene.subject, scene.startTick};
	auto known = jumpSeenShares_.find(key);
	if (known != jumpSeenShares_.end()) {
		return known->second;
	}
	if (inputs.IsBudgetSpent()) {
		budgetStats_.deferredJudgments++;
		return 0.0f;
	}
	float share = JumpCameraOf(inputs, scene).seenShare;
	if (inputs.IsBudgetSpent()) {
		budgetStats_.deferredJudgments++;
		return 0.0f;
	}
	jumpSeenShares_.emplace(key, share);
	return share;
}

float PlannedRigs::WorldSpotQualityOf(const PlanInputs &inputs, const PlannedScene &scene) {
	if (qualityTick_ != inputs.broadcastTick) {
		qualities_.clear();
		qualityTick_ = inputs.broadcastTick;
	}
	std::tuple<int, int, int> key{PlannedRigIndex(scene.type), scene.point, inputs.lookaheadTick};
	auto known = qualities_.find(key);
	if (known != qualities_.end()) {
		return known->second;
	}
	if (inputs.IsBudgetSpent()) {
		budgetStats_.deferredJudgments++;
		return 0.0f;
	}
	float quality = WorldSpotQuality(inputs, scene, tuning_);
	if (inputs.IsBudgetSpent()) {
		budgetStats_.deferredJudgments++;
		return 0.0f;
	}
	qualities_.emplace(key, quality);
	return quality;
}

void PlannedRigs::SetMaxFlight(float seconds) {
	if (!std::isfinite(seconds) || seconds <= 0.0f) {
		throw std::invalid_argument("the longest flight must be a positive number of seconds, not " +
		                            std::to_string(seconds));
	}
	tuning_.maxFlightSeconds = seconds;
}

void PlannedRigs::Reset() {
	jumpSeenShares_.clear();
	jumpCameras_.clear();
	qualities_.clear();
	qualityTick_ = 0;
	traces_.Clear();
	chokes_ = ChokeMemo{};
	space_ = FreeSpace(tuning_.gridCell, tuning_.hull, tuning_.gridCoarseFactor);
	Stop();
}

void PlannedRigs::ForgetChokes() {
	std::unique_ptr<FreeSpace> space = std::move(chokes_.space);
	chokes_ = ChokeMemo{};
	chokes_.space = std::move(space);
}

void PlannedRigs::Begin(const PlannedScene &scene, int broadcastTick) {
	if (onAir_ && scene_.SameAs(scene)) {
		return;
	}
	onAir_ = true;
	scene_ = scene;
	memory_ = SceneMemory{};
	startTick_ = broadcastTick;
	plan_.clear();
	hasSent_ = false;
}

void PlannedRigs::Stop() {
	onAir_ = false;
	plan_.clear();
	hasSent_ = false;
	memory_ = SceneMemory{};
}

void PlannedRigs::TakeSentPoses(int broadcastTick, const World &world, std::vector<PlanPose> &sent) {
	size_t taken = 0;
	while (taken < plan_.size() && plan_[taken].tick < broadcastTick) {
		plan_[taken].usable = IsPlannedPoseUsable(plan_[taken], scene_.type, world);
		sent.push_back(plan_[taken]);
		lastSent_ = plan_[taken];
		hasSent_ = true;
		taken++;
	}
	plan_.erase(plan_.begin(), plan_.begin() + static_cast<long>(taken));
}

bool PlannedRigs::PlanReaches(int tick) const {
	return !plan_.empty() && plan_.back().tick >= tick;
}

void PlannedRigs::Replan(const PlanInputs &inputs, int shotEndTick) {
	if (!onAir_) {
		return;
	}
	int broadcastTick = inputs.broadcastTick;
	int nearTick = broadcastTick + inputs.Ticks(tuning_.budgetNearSeconds);
	bool isSpent = inputs.IsBudgetSpent();
	if (isSpent && PlanReaches(nearTick)) {
		budgetStats_.keptPlans++;
		return;
	}
	int planEnd = std::max(shotEndTick, broadcastTick) + inputs.Ticks(tuning_.tailSeconds);
	planEnd = std::min({planEnd, broadcastTick + inputs.Ticks(tuning_.horizonSeconds), inputs.lookaheadTick});
	if (isSpent) {
		planEnd = std::min(planEnd, nearTick);
	}

	PathRequest request;
	request.limits = LimitsOf(scene_.type, tuning_);
	request.tickInterval = inputs.tickInterval;
	request.startsShot = !hasSent_;
	request.budget = inputs.traces;
	request.alwaysUntilTick = nearTick;
	request.routeCells = tuning_.stepRouteCells;
	if (hasSent_) {
		request.start = lastSent_;
	} else {
		// Nothing went on air yet (the shot's first plan, or a plan whose
		// first targets were invalid): from the first pose tick of the shot
		// that is not broadcast already.
		int behindTicks = std::max(0, broadcastTick - startTick_);
		int posesBehind = (behindTicks + tuning_.poseTicks - 1) / tuning_.poseTicks;
		request.start.tick = startTick_ + posesBehind * tuning_.poseTicks;
	}
	if (planEnd < request.start.tick + (hasSent_ ? tuning_.poseTicks : 0)) {
		plan_.clear();
		return;
	}

	space_.AddPlayersUpTo(inputs.snapshots, inputs.lookaheadTick);
	memory_.hasCamera = hasSent_;
	memory_.camera = lastSent_.origin;
	memory_.hasJumpCamera = scene_.type == PlannedRigType::Jump;
	if (memory_.hasJumpCamera) {
		memory_.jumpCamera = JumpCameraOf(inputs, scene_);
	}
	request.targets = SceneTargets(inputs, scene_, memory_, request.start.tick, planEnd, tuning_);
	size_t wantedPoses = request.targets.size();
	bool isWorldRig = scene_.type == PlannedRigType::Wide || scene_.type == PlannedRigType::Point ||
	                  scene_.type == PlannedRigType::Push;
	// The targets up to the first at or after the near horizon.
	int nearPoses = (nearTick - request.start.tick + tuning_.poseTicks - 1) / tuning_.poseTicks;
	size_t nearCount = static_cast<size_t>(std::max(0, nearPoses) + 1);
	KeepTargetsClear(request.targets, space_, inputs.world, tuning_.HullOf(request.limits),
	                 isWorldRig ? tuning_.worldMinReach : 0.0f, nearCount, inputs.traces);
	plan_ = PlanPath(request, space_, inputs.world, tuning_);
	bool isShortened = request.targets.size() < wantedPoses ||
	                   (!plan_.empty() && plan_.back().tick < request.start.tick +
	                                                          static_cast<int>(wantedPoses - 1) * tuning_.poseTicks);
	if (isSpent || isShortened) {
		budgetStats_.shortenedPlans++;
	}
}

bool PlannedRigs::PoseAt(int tick, PlanPose &pose) const {
	bool found = false;
	if (hasSent_ && lastSent_.tick <= tick) {
		pose = lastSent_;
		found = true;
	}
	for (const PlanPose &planned : plan_) {
		if (planned.tick > tick) {
			break;
		}
		pose = planned;
		found = true;
	}
	return found;
}

bool PlannedRigs::FramePoseAt(int tick, Vec3 &origin, Vec3 &look) const {
	if (!onAir_ || (hasSent_ && tick < lastSent_.tick)) {
		return false;
	}
	const PlanPose *before = hasSent_ ? &lastSent_ : nullptr;
	const PlanPose *after = nullptr;
	for (const PlanPose &planned : plan_) {
		if (planned.tick > tick) {
			after = &planned;
			break;
		}
		before = &planned;
	}
	if (before == nullptr && after == nullptr) {
		return false;
	}
	if (before == nullptr) {
		origin = after->origin;
		look = after->look;
		return true;
	}
	if (after == nullptr || after->jumped || before->tick == tick) {
		origin = before->origin;
		look = before->look;
		return true;
	}
	float share = static_cast<float>(tick - before->tick) / static_cast<float>(after->tick - before->tick);
	origin = before->origin + (after->origin - before->origin) * share;
	look = before->look + (after->look - before->look) * share;
	return true;
}

bool PlannedRigs::IsPlanSeeing(const PlanInputs &inputs, const PlannedScene &scene, int fromTick, int toTick) const {
	if (!onAir_ || !scene_.SameAs(scene)) {
		return true;
	}
	int blindUntil = std::min(toTick, fromTick + inputs.Ticks(tuning_.worldBlindSeconds));
	int judged = 0;
	for (const PlanPose &pose : plan_) {
		if (pose.tick < fromTick || pose.tick > blindUntil) {
			continue;
		}
		// What the flown camera looks at, which trails its target's look.
		PlanPose flown = pose;
		flown.targetLook = pose.look;
		if (IsPlannedPoseUsable(flown, scene_.type, inputs.world)) {
			return true;
		}
		judged++;
	}
	return judged == 0;
}

int PlannedRigs::SteadyUntil(const PlanInputs &inputs, const PlannedScene &scene, int fromTick, int toTick) const {
	switch (scene.type) {
		case PlannedRigType::Follow:
			return FollowSteadyUntil(inputs, scene, fromTick, toTick, tuning_);
		case PlannedRigType::Wide:
			return IsPlanSeeing(inputs, scene, fromTick, toTick)
			           ? inputs.rigs.LookSteadyUntil(kRigWide, fromTick, toTick, kNoPoint)
			           : 0;
		case PlannedRigType::Point:
			return IsPlanSeeing(inputs, scene, fromTick, toTick)
			           ? inputs.rigs.LookSteadyUntil(kRigPoint, fromTick, toTick, scene.point)
			           : 0;
		case PlannedRigType::Rollout:
			// From the round start on, the team frozen in its spawn.
			return fromTick < scene.endTick ? std::min(toTick, scene.endTick) : 0;
		case PlannedRigType::Jump: {
			bool started = fromTick >= scene.startTick - inputs.Ticks(tuning_.jumpEarliestSeconds);
			return started && fromTick < scene.endTick ? std::min(toTick, scene.endTick) : 0;
		}
		case PlannedRigType::Push:
			return fromTick >= scene.startTick && fromTick < scene.endTick ? std::min(toTick, scene.endTick) : 0;
	}
	return 0;
}

}  // namespace director
