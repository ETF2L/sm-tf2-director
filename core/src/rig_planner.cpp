// Copyright 2026 ETF2L Contributors, Dave
#include "director/rig_planner.h"

#include <algorithm>
#include <cmath>

#include "director/free_space.h"
#include "director/rig_math.h"
#include "director/trace_memo.h"
#include "director/world.h"

namespace director {

namespace {

// The look point stays at least this far in front of the camera.
constexpr float kMinLookDistance = 64.0f;
// A path that is blocked checks for a route around the wall this often.
constexpr int kRouteCheckPoses = 4;
// A target this many grid cells away is reached by sliding along walls.
constexpr float kSlideCells = 2.0f;

Vec3 ClampLength(Vec3 vector, float limit) {
	float length = Length(vector);
	return length > limit && length > 0.0f ? vector * (limit / length) : vector;
}

// Where a camera whose box has hull and should stand at wanted fits when it
// cuts there: wanted, else as far from the anchor towards wanted as the world
// leaves room, else the free place nearest wanted.
Vec3 PlaceThatFits(Vec3 anchor, Vec3 wanted, FreeSpace &space, const World &world, float hull) {
	if (RigBoxFits(world, wanted, hull)) {
		return wanted;
	}
	if (RigBoxFits(world, anchor, hull)) {
		Vec3 mins{-hull, -hull, -hull};
		Vec3 maxs{hull, hull, hull};
		Trace trace = world.TraceHull(anchor, wanted, mins, maxs, Mask::SolidBrushOnly);
		Vec3 back = trace.end - Normalize(wanted - anchor) * 1.0f;
		if (RigBoxFits(world, back, hull)) {
			return back;
		}
	}
	Vec3 place = wanted;
	space.NearestFit(wanted, world, place);
	return place;
}

class PathFollower {
public:
	PathFollower(const PathRequest &request, FreeSpace &space, const World &world, const PlanTuning &tuning)
	    : request_(request), space_(space), world_(world), tuning_(tuning) {
		dt_ = static_cast<float>(tuning.poseTicks) * request.tickInterval;
		speedLimit_ = request.limits.speed * tuning.limitMargin;
		turnLimit_ = request.limits.turn * tuning.limitMargin;
		hull_ = tuning.HullOf(request.limits);
		hasPose_ = !request.startsShot;
		routeBudget_.traces = request.budget;
		routeBudget_.cellsLeft = request.routeCells;
	}

	std::vector<PlanPose> Run() {
		std::vector<PlanPose> poses;
		const std::vector<PlanTarget> &targets = request_.targets;
		if (targets.empty()) {
			return poses;
		}
		pose_ = request_.start;
		relativeVelocity_ = request_.start.relativeVelocity;
		size_t first = 1;
		if (request_.startsShot) {
			first = 0;
		}
		for (size_t index = first; index < targets.size(); index++) {
			pose_.tick = request_.start.tick + static_cast<int>(index) * tuning_.poseTicks;
			bool isPastNear = !poses.empty() && poses.back().tick >= request_.alwaysUntilTick;
			if (isPastNear && IsBudgetSpent()) {
				break;
			}
			searchedThisPose_ = false;
			pose_.jumped = false;
			pose_.cause = RigJump::None;
			Step(index);
			if (!hasPose_) {
				continue;
			}
			pose_.relativeVelocity = relativeVelocity_;
			poses.push_back(pose_);
		}
		return poses;
	}

private:
	const PlanTarget &TargetAt(size_t index) const { return request_.targets[index]; }
	bool IsBudgetSpent() const { return request_.budget != nullptr && request_.budget->IsSpent(); }

	// The target's motion from the pose before, which the camera follows.
	Vec3 TargetVelocity(size_t index) const {
		if (index == 0 || !TargetAt(index - 1).valid) {
			return {};
		}
		return ClampLength((TargetAt(index).origin - TargetAt(index - 1).origin) * (1.0f / dt_), speedLimit_);
	}

	// The turn rate the target's view asks for from this pose to the next.
	float TargetTurnRate(size_t index) const {
		if (index + 1 >= request_.targets.size() || !TargetAt(index + 1).valid) {
			return 0.0f;
		}
		Vec3 now = Normalize(TargetAt(index).look - TargetAt(index).origin);
		Vec3 next = Normalize(TargetAt(index + 1).look - TargetAt(index + 1).origin);
		return DegreesBetween(now, next) / dt_;
	}

	void CutTo(const PlanTarget &target, RigJump cause) {
		Vec3 place = PlaceThatFits(target.anchor, target.origin, space_, world_, hull_);
		bool isNowhereElse = cause != RigJump::Start && Distance(place, pose_.origin) < 1.0f;
		if (isNowhereElse) {
			return;
		}
		pose_.origin = place;
		pose_.velocity = Vec3{};
		relativeVelocity_ = Vec3{};
		pose_.direction = Normalize(target.look - pose_.origin);
		if (Length(pose_.direction) == 0.0f) {
			pose_.direction = {1.0f, 0.0f, 0.0f};
		}
		pose_.turnRate = 0.0f;
		pose_.jumped = true;
		pose_.cause = cause;
		route_.clear();
	}

	// Looks for a way around the wall between the camera and the target;
	// returns false when there is none short enough to fly.
	bool StartRoute(const PlanTarget &target) {
		searchedThisPose_ = true;
		std::vector<Vec3> route;
		if (!space_.Route(pose_.origin, target.origin, world_, tuning_.routeMaxCells, route, &routeBudget_)) {
			return false;
		}
		if (FreeSpace::LengthOf(route) > speedLimit_ * tuning_.maxFlightSeconds) {
			return false;
		}
		route_ = route;
		routeIndex_ = 1;
		return true;
	}

	Vec3 WantedVelocity(size_t index, const PlanTarget &target) {
		// On to the next route point once this one is reached and the way
		// to the next is clear.
		while (!route_.empty() && routeIndex_ + 1 < route_.size() &&
		       Distance(pose_.origin, route_[routeIndex_]) < tuning_.routeReachDistance &&
		       space_.IsClear(pose_.origin, route_[routeIndex_ + 1], world_)) {
			routeIndex_++;
		}
		bool onLastLeg = route_.empty() || routeIndex_ + 1 >= route_.size();
		if (!onLastLeg) {
			return Normalize(route_[routeIndex_] - pose_.origin) * speedLimit_;
		}
		route_.clear();
		// The target's motion to this pose, plus closing what the camera
		// trails the target of the pose before by.
		bool hasPrevious = index > 0 && TargetAt(index - 1).valid;
		Vec3 trailed = (hasPrevious ? TargetAt(index - 1).origin : target.origin) - pose_.origin;
		return TargetVelocity(index) + trailed * tuning_.positionGain;
	}

	Vec3 Accelerate(Vec3 wanted) const {
		wanted = ClampLength(wanted, speedLimit_);
		Vec3 change = ClampLength(wanted - pose_.velocity, request_.limits.acceleration * dt_);
		return ClampLength(pose_.velocity + change, speedLimit_);
	}

	// Riding with the anchor: the camera's offset from it moves within the
	// limits; walls pull it towards the anchor at once.
	void MoveWithAnchor(size_t index, const PlanTarget &target) {
		Vec3 previousAnchor = index > 0 && TargetAt(index - 1).valid ? TargetAt(index - 1).anchor : target.anchor;
		Vec3 offset = pose_.origin - previousAnchor;
		Vec3 wantedOffset = target.origin - target.anchor;
		Vec3 offsetMotion;
		Vec3 trailed = wantedOffset - offset;
		if (index > 0 && TargetAt(index - 1).valid) {
			Vec3 previousOffset = TargetAt(index - 1).origin - TargetAt(index - 1).anchor;
			offsetMotion = (wantedOffset - previousOffset) * (1.0f / dt_);
			trailed = previousOffset - offset;
		}
		Vec3 wanted = ClampLength(offsetMotion + trailed * tuning_.positionGain, speedLimit_);
		Vec3 change = ClampLength(wanted - relativeVelocity_, request_.limits.acceleration * dt_);
		relativeVelocity_ = ClampLength(relativeVelocity_ + change, speedLimit_);
		Vec3 next = target.anchor + offset + relativeVelocity_ * dt_;

		Vec3 clear;
		if (!RigClearPathWithHull(world_, target.anchor, next, hull_, clear)) {
			next = clear - Normalize(next - target.anchor) * 1.0f;
			relativeVelocity_ = Vec3{};
		}
		// Pulled in past a corner: as far towards there as the way allows.
		Vec3 reached;
		if (!RigClearPathWithHull(world_, pose_.origin, next, hull_, reached) &&
		    Distance(reached, pose_.origin) > 1.0f) {
			next = reached - Normalize(next - pose_.origin) * 0.5f;
		}
		pose_.velocity = (next - pose_.origin) * (1.0f / dt_);
		pose_.origin = next;
	}

	// Moves at velocity if the box flies clear; returns false where it does not.
	bool TryStep(Vec3 velocity) {
		Vec3 next = pose_.origin + velocity * dt_;
		if (!space_.IsClear(pose_.origin, next, world_)) {
			return false;
		}
		pose_.velocity = velocity;
		pose_.origin = next;
		return true;
	}

	// Along the wall that stops velocity: its part along the wall's plane.
	bool Slide(Vec3 velocity) {
		Vec3 mins{-hull_, -hull_, -hull_};
		Vec3 maxs{hull_, hull_, hull_};
		Trace trace = world_.TraceHull(pose_.origin, pose_.origin + velocity * dt_, mins, maxs, Mask::SolidBrushOnly);
		if (!trace.hit || Length(trace.normal) == 0.0f) {
			return false;
		}
		return TryStep(velocity - trace.normal * Dot(velocity, trace.normal));
	}

	void Move(size_t index, const PlanTarget &target) {
		if (request_.limits.relativeToAnchor) {
			MoveWithAnchor(index, target);
			return;
		}
		bool checkRoute = route_.empty() && --routeCountdown_ <= 0;
		if (checkRoute) {
			routeCountdown_ = kRouteCheckPoses;
			// Behind a wall and no way around it short enough: cut, unless the
			// target is so near that sliding along the wall gets there.
			bool isNear = Distance(pose_.origin, target.origin) <= kSlideCells * tuning_.gridCell;
			if (!space_.IsClear(pose_.origin, target.origin, world_) && !StartRoute(target) && !isNear) {
				CutTo(target, RigJump::Blocked);
				return;
			}
		}

		Vec3 velocity = Accelerate(WantedVelocity(index, target));
		if (TryStep(velocity)) {
			return;
		}
		// A search of this pose found no route already: the camera has not
		// moved since, and the same search finds none again.
		bool mayRoute = route_.empty() && !searchedThisPose_;
		if (mayRoute && StartRoute(target) && TryStep(Accelerate(WantedVelocity(index, target)))) {
			return;
		}
		route_.clear();
		if (Slide(velocity)) {
			return;
		}
		pose_.velocity = Vec3{};
		// Stuck inside the world (a place that touched it): out to the target.
		if (!space_.Fits(pose_.origin, world_)) {
			CutTo(target, RigJump::Blocked);
		}
	}

	void Turn(size_t index, const PlanTarget &target) {
		Vec3 wanted = Normalize(target.look - pose_.origin);
		if (Length(wanted) == 0.0f) {
			return;
		}
		float angle = DegreesBetween(pose_.direction, wanted);
		float wantedRate = std::min(turnLimit_, angle * tuning_.turnGain + TargetTurnRate(index));
		float step = request_.limits.turnAcceleration * dt_;
		float rate = std::clamp(wantedRate, pose_.turnRate - step, pose_.turnRate + step);
		rate = std::clamp(rate, 0.0f, turnLimit_);
		float turned = std::min(angle, rate * dt_);
		pose_.direction = RotateTowards(pose_.direction, wanted, turned);
		pose_.turnRate = turned / dt_;
	}

	// Slows down to a stop within the limits, turning after the target's look.
	void Hold(size_t index, const PlanTarget &target) {
		route_.clear();
		Vec3 velocity = Accelerate(Vec3{});
		if (!TryStep(velocity)) {
			pose_.velocity = Vec3{};
		}
		Turn(index, target);
	}

	void Step(size_t index) {
		const PlanTarget &target = TargetAt(index);
		if (!target.valid) {
			pose_.velocity = Vec3{};
			pose_.turnRate = 0.0f;
			pose_.hasTarget = false;
			return;
		}
		pose_.hasTarget = true;
		pose_.targetLook = target.look;
		pose_.targetAnchor = target.anchor;
		bool isFirst = !hasPose_;
		bool isTooFar = !request_.limits.relativeToAnchor &&
		                Distance(pose_.origin, target.origin) > speedLimit_ * tuning_.maxFlightSeconds;
		if (isFirst || isTooFar) {
			CutTo(target, isFirst ? RigJump::Start : RigJump::NewScene);
			hasPose_ = true;
		} else if (target.holdsPlace) {
			Hold(index, target);
		} else {
			Move(index, target);
			if (!pose_.jumped) {
				Turn(index, target);
			}
		}
		float lookDistance = std::max(kMinLookDistance, Distance(pose_.origin, target.look));
		pose_.look = pose_.origin + pose_.direction * lookDistance;
	}

	const PathRequest &request_;
	FreeSpace &space_;
	const World &world_;
	const PlanTuning &tuning_;
	float dt_ = 0.0f;
	float speedLimit_ = 0.0f;
	float turnLimit_ = 0.0f;
	float hull_ = 0.0f;  // the camera's clearance: the free space's for world rigs
	PlanPose pose_;
	// False until a path that starts a shot cut to its first valid target.
	bool hasPose_ = false;
	std::vector<Vec3> route_;
	size_t routeIndex_ = 0;
	int routeCountdown_ = 0;
	// True once this pose searched a route (StartRoute).
	bool searchedThisPose_ = false;
	// What the plan's route searches may spend of the director step.
	RouteBudget routeBudget_;
	Vec3 relativeVelocity_;
};

}  // namespace

std::vector<PlanTarget> SmoothTargets(const std::vector<PlanTarget> &targets, int halfWindow) {
	std::vector<PlanTarget> smoothed = targets;
	int count = static_cast<int>(targets.size());
	for (int index = 0; index < count; index++) {
		if (!targets[static_cast<size_t>(index)].valid) {
			continue;
		}
		int reach = std::min({halfWindow, index, count - 1 - index});
		Vec3 origin, look, anchor;
		float weight = 0.0f;
		for (int offset = -reach; offset <= reach; offset++) {
			const PlanTarget &other = targets[static_cast<size_t>(index + offset)];
			if (!other.valid) {
				continue;
			}
			origin = origin + other.origin;
			look = look + other.look;
			anchor = anchor + other.anchor;
			weight += 1.0f;
		}
		smoothed[static_cast<size_t>(index)].origin = origin * (1.0f / weight);
		smoothed[static_cast<size_t>(index)].look = look * (1.0f / weight);
		smoothed[static_cast<size_t>(index)].anchor = anchor * (1.0f / weight);
	}
	return smoothed;
}

void KeepTargetsClear(std::vector<PlanTarget> &targets, FreeSpace &space, const World &world, float hull,
                      float minReachShare, size_t alwaysCount, const TraceMemo *budget) {
	Vec3 mins{-hull, -hull, -hull};
	Vec3 maxs{hull, hull, hull};
	for (size_t index = 0; index < targets.size(); index++) {
		if (index >= alwaysCount && budget != nullptr && budget->IsSpent()) {
			targets.resize(index);
			break;
		}
		PlanTarget &target = targets[index];
		if (!target.valid) {
			continue;
		}
		Trace trace = world.TraceHull(target.anchor, target.origin, mins, maxs, Mask::SolidBrushOnly);
		// An anchor inside the world (fraction 0) says nothing about the way.
		if (trace.hit && trace.fraction > 0.0f) {
			if (trace.fraction < minReachShare) {
				target.holdsPlace = true;
				continue;
			}
			target.origin = trace.end - Normalize(target.origin - target.anchor) * 1.0f;
		}
		if (!RigBoxFits(world, target.origin, hull)) {
			space.NearestFit(target.origin, world, target.origin);
		}
	}
}

float DegreesBetween(Vec3 a, Vec3 b) {
	float cross = Length(Cross(a, b));
	return RadToDeg(std::atan2(cross, Dot(a, b)));
}

Vec3 RotateTowards(Vec3 from, Vec3 to, float degrees) {
	float angle = DegreesBetween(from, to);
	if (angle <= degrees || angle == 0.0f) {
		return to;
	}
	Vec3 axis = Cross(from, to);
	float axisLength = Length(axis);
	if (axisLength < 1.0e-6f) {
		// Opposite directions: turn about any axis across from.
		axis = std::fabs(from.z) < 0.9f ? Cross(from, Vec3{0.0f, 0.0f, 1.0f}) : Cross(from, Vec3{1.0f, 0.0f, 0.0f});
		axisLength = Length(axis);
	}
	axis = axis * (1.0f / axisLength);
	float radians = DegToRad(degrees);
	float c = std::cos(radians), s = std::sin(radians);
	// Rodrigues' rotation of from about axis, which is perpendicular to it.
	Vec3 rotated = from * c + Cross(axis, from) * s;
	return Normalize(rotated);
}

std::vector<PlanPose> PlanPath(const PathRequest &request, FreeSpace &space, const World &world,
                               const PlanTuning &tuning) {
	PathFollower follower(request, space, world, tuning);
	return follower.Run();
}

}  // namespace director
