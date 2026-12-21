// Copyright 2026 ETF2L Contributors, Dave
//
// Vectors as SourcePawn has them: three 32-bit floats, with the operations the
// director uses. Everything is float on purpose, so the library computes what
// the plugin computed.
#pragma once

#include <cmath>

namespace director {

struct Vec3 {
	float x = 0.0f;
	float y = 0.0f;
	float z = 0.0f;

	float &operator[](int axis) { return axis == 0 ? x : (axis == 1 ? y : z); }
	float operator[](int axis) const { return axis == 0 ? x : (axis == 1 ? y : z); }
	bool operator==(const Vec3 &other) const { return x == other.x && y == other.y && z == other.z; }
	bool operator!=(const Vec3 &other) const { return !(*this == other); }
};

inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(Vec3 a, float factor) { return {a.x * factor, a.y * factor, a.z * factor}; }

inline float Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 Cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
// GetVectorLength
inline float Length(Vec3 a) { return std::sqrt(Dot(a, a)); }
// GetVectorDistance
inline float Distance(Vec3 a, Vec3 b) { return Length(a - b); }
// NormalizeVector: the zero vector stays zero.
inline Vec3 Normalize(Vec3 a) {
	float length = Length(a);
	return length == 0.0f ? Vec3{} : a * (1.0f / length);
}

constexpr float kPi = 3.14159265358979323846f;
inline float DegToRad(float degrees) { return degrees * (kPi / 180.0f); }
inline float RadToDeg(float radians) { return radians * (180.0f / kPi); }

// GetAngleVectors' forward vector for pitch and yaw in degrees: the SDK's
// AngleVectors, DEG2RAD (a float product with M_PI_F / 180.f) and SinCos
// (sinf and cosf), as SourceMod 1.12's binary computes it.
inline Vec3 Forward(float pitch, float yaw) {
	float sy = std::sin(DegToRad(yaw)), cy = std::cos(DegToRad(yaw));
	float sp = std::sin(DegToRad(pitch)), cp = std::cos(DegToRad(pitch));
	return {cp * cy, cp * sy, -sp};
}

// M_PI of the SDK's mathlib.h, a double.
constexpr double kMathlibPi = 3.14159265358979323846;

// One angle of the SDK's VectorAngles: `atan2(y, x) * 180 / M_PI` with the
// float atan2f, a float product with 180 and a double division by M_PI,
// rounded to float; below 0 (compared in double, as SourceMod's binary does)
// it is raised by 360.
inline float VectorAngle(float y, float x) {
	double degrees = static_cast<double>(std::atan2(y, x) * 180.0f) / kMathlibPi;
	float angle = static_cast<float>(degrees);
	return degrees < 0.0 ? angle + 360.0f : angle;
}

// GetVectorAngles (the SDK's VectorAngles, read from SourceMod 1.12's
// sourcemod.2.tf2.so): pitch and yaw in degrees, 0 to 360.
inline void AnglesOf(Vec3 direction, float &pitch, float &yaw) {
	if (direction.y == 0.0f && direction.x == 0.0f) {
		yaw = 0.0f;
		pitch = direction.z > 0.0f ? 270.0f : 90.0f;
		return;
	}
	yaw = VectorAngle(direction.y, direction.x);
	float flat = std::sqrt(direction.x * direction.x + direction.y * direction.y);
	pitch = VectorAngle(-direction.z, flat);
}

// The difference from value to target on a circle of 360 degrees, -180 to
// 180: snapshots.inc's and rig_math.inc's loops that add or take 360 until
// it lies there. A float minus 360 rounds back to itself from 2^33 on, so a
// difference of more than ten turns, which no recorded angle gives, is
// wrapped with std::remainder first (only the loops' rounding differs); a
// difference that is no finite number is 0.
constexpr float kAngleLoopTurns = 3600.0f;
inline float WrappedDifference(float target, float value) {
	float difference = target - value;
	if (!std::isfinite(difference)) {
		return 0.0f;
	}
	if (std::fabs(difference) > kAngleLoopTurns) {
		difference = std::remainder(difference, 360.0f);
	}
	while (difference > 180.0f) {
		difference -= 360.0f;
	}
	while (difference < -180.0f) {
		difference += 360.0f;
	}
	return difference;
}

// ------------------------------------------------- SourcePawn and SourceMod

// What SourcePawn's JIT (x86) gives for a value outside the int range or NaN.
constexpr int kPawnIntOverflow = static_cast<int>(0x80000000u);

inline int PawnInt(double value) {
	if (!(value >= -2147483648.0 && value < 2147483648.0)) {
		return kPawnIntOverflow;
	}
	return static_cast<int>(value);
}

// RoundToCeil, RoundToFloor and RoundToZero as the JIT computes them.
inline int RoundToCeil(float value) { return PawnInt(std::ceil(static_cast<double>(value))); }
inline int RoundToFloor(float value) { return PawnInt(std::floor(static_cast<double>(value))); }
inline int RoundToZero(float value) { return PawnInt(std::trunc(static_cast<double>(value))); }
// RoundToNearest: cvtss2si in the default rounding mode, ties to even.
inline int RoundToNearest(float value) { return PawnInt(std::nearbyint(static_cast<double>(value))); }

// float.inc's FLOAT_PI and its DegToRad and RadToDeg stocks, which differ
// from the engine's DEG2RAD in the order of their operations.
constexpr float kFloatPi = 3.1415926535897932384626433832795f;
inline float PawnDegToRad(float angle) { return (angle * kFloatPi) / 180.0f; }
inline float PawnRadToDeg(float angle) { return (angle * 180.0f) / kFloatPi; }

// SourceMod's Cosine, Sine and ArcTangent2 natives: the float overloads of
// the C++ library, libstdc++ on Linux. Other libraries, MSVC's among them,
// can round them differently.
inline float Cosine(float radians) { return std::cos(radians); }
inline float Sine(float radians) { return std::sin(radians); }
inline float ArcTangent2(float y, float x) { return std::atan2(y, x); }

}  // namespace director

// _M_IX86_FP is MSVC's SSE level on 32-bit x86, where it defines no __SSE__.
#if defined(__SSE__) || defined(__x86_64__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 1)
#include <xmmintrin.h>
#define DIRECTOR_HAS_SSE_RSQRT 1
#endif

namespace director {

// SourceMod's NormalizeVector native: the SDK's inline VectorNormalize, an
// SSE reciprocal square root estimate refined by one Newton step, not an
// exact division. The estimate is the CPU's own (it differs between Intel
// and AMD), so results match the plugin on the same kind of CPU. Without SSE
// it falls back to 1 / sqrtf.
inline Vec3 NativeNormalizeVector(Vec3 vector) {
	float squaredLength = vector.x * vector.x + vector.y * vector.y + vector.z * vector.z + 1.0e-10f;
	float inverseLength;
#ifdef DIRECTOR_HAS_SSE_RSQRT
	__m128 squared = _mm_load_ss(&squaredLength);
	__m128 estimate = _mm_rsqrt_ss(squared);
	__m128 refined = _mm_mul_ss(estimate, estimate);
	refined = _mm_mul_ss(refined, squared);
	refined = _mm_sub_ss(_mm_set_ss(3.0f), refined);
	refined = _mm_mul_ss(refined, _mm_set_ss(0.5f));
	estimate = _mm_mul_ss(estimate, refined);
	_mm_store_ss(&inverseLength, estimate);
#else
	inverseLength = 1.0f / std::sqrt(squaredLength);
#endif
	return {vector.x * inverseLength, vector.y * inverseLength, vector.z * inverseLength};
}

}  // namespace director
