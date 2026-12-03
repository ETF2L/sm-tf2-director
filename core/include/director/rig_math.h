// Copyright 2026 ETF2L Contributors, Dave
//
// Geometry and smoothing for the camera rigs (rig_math.inc): hull traces
// against the world, critically damped springs and orbit positions, with the
// plugin's float operations in its order.
#pragma once

#include "director/math.h"

namespace director {

class World;

// RigMath_ClearPath: traces a RIG_HULL box from from to to. Returns true if
// the path is clear; clear receives the reachable end point, pulled back from
// any wall.
bool RigClearPath(const World &world, Vec3 from, Vec3 to, Vec3 &clear);
// RigMath_ClearPathWithHull: the same with a box of hull to each side.
bool RigClearPathWithHull(const World &world, Vec3 from, Vec3 to, float hull, Vec3 &clear);
// True if a box of hull to each side fits at point, inside the world.
bool RigBoxFits(const World &world, Vec3 point, float hull);

// RigMath_Spring: a critically damped spring towards target, stable for any step.
void RigSpring(float &value, float &rate, float target, float omega, float dt);
// RigMath_SpringAngle: the spring towards the nearest turn to target, the
// value wrapped back into -180 to 180 when it leaves it.
void RigSpringAngle(float &value, float &rate, float target, float omega, float dt);
// RigMath_AngleDifference: target minus value, wrapped to -180 to 180
// (WrappedDifference of math.h, the same loops as snapshots.inc's).
float RigAngleDifference(float target, float value);

// RigMath_Clamp.
float RigClamp(float value, float low, float high);
// RigMath_ShareOfPath: how far along from from to to the point reached lies,
// 0 to 1; 1 for a path shorter than 1 unit.
float RigShareOfPath(Vec3 from, Vec3 to, Vec3 reached);
// RigMath_Lerp.
Vec3 RigLerp(Vec3 from, Vec3 to, float share);
// RigMath_OrbitPoint: the point at distance from center, at yaw and pitch.
Vec3 RigOrbitPoint(Vec3 center, float yaw, float pitch, float distance);

}  // namespace director
