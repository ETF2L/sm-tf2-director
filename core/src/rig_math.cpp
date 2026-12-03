// Copyright 2026 ETF2L Contributors, Dave
#include "director/rig_math.h"

#include "director/rigs.h"
#include "director/world.h"

namespace director {

bool RigClearPath(const World &world, Vec3 from, Vec3 to, Vec3 &clear) {
	return RigClearPathWithHull(world, from, to, kRigHull, clear);
}

bool RigClearPathWithHull(const World &world, Vec3 from, Vec3 to, float hull, Vec3 &clear) {
	Vec3 mins{-hull, -hull, -hull};
	Vec3 maxs{hull, hull, hull};
	Trace trace = world.TraceHull(from, to, mins, maxs, Mask::SolidBrushOnly);
	if (!trace.hit) {
		clear = to;
		return true;
	}

	clear = trace.end;
	return false;
}

bool RigBoxFits(const World &world, Vec3 point, float hull) {
	Vec3 mins{-hull, -hull, -hull};
	Vec3 maxs{hull, hull, hull};
	return !world.TraceHull(point, point, mins, maxs, Mask::SolidBrushOnly).hit && !world.PointOutsideWorld(point);
}

void RigSpring(float &value, float &rate, float target, float omega, float dt) {
	float f = 1.0f + 2.0f * dt * omega;
	float oo = omega * omega;
	float hoo = dt * oo;
	float hhoo = dt * hoo;
	float detInverse = 1.0f / (f + hhoo);
	float detValue = f * value + dt * rate + hhoo * target;
	float detRate = rate + hoo * (target - value);
	value = detValue * detInverse;
	rate = detRate * detInverse;
}

void RigSpringAngle(float &value, float &rate, float target, float omega, float dt) {
	float nearest = value + RigAngleDifference(target, value);
	RigSpring(value, rate, nearest, omega, dt);
	if (value > 180.0f || value < -180.0f) {
		value = RigAngleDifference(value, 0.0f);
	}
}

float RigAngleDifference(float target, float value) {
	return WrappedDifference(target, value);
}

float RigClamp(float value, float low, float high) {
	if (value < low) {
		return low;
	}
	return value > high ? high : value;
}

float RigShareOfPath(Vec3 from, Vec3 to, Vec3 reached) {
	float full = Distance(from, to);
	if (full < 1.0f) {
		return 1.0f;
	}
	return Distance(from, reached) / full;
}

Vec3 RigLerp(Vec3 from, Vec3 to, float share) {
	Vec3 result;
	for (int axis = 0; axis < 3; axis++) {
		result[axis] = from[axis] + (to[axis] - from[axis]) * share;
	}
	return result;
}

Vec3 RigOrbitPoint(Vec3 center, float yaw, float pitch, float distance) {
	float horizontal = distance * Cosine(PawnDegToRad(pitch));
	Vec3 result;
	result.x = center.x + Cosine(PawnDegToRad(yaw)) * horizontal;
	result.y = center.y + Sine(PawnDegToRad(yaw)) * horizontal;
	result.z = center.z + distance * Sine(PawnDegToRad(pitch));
	return result;
}

}  // namespace director
