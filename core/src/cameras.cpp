// Copyright 2026 ETF2L Contributors, Dave
#include "director/cameras.h"

namespace director {

bool IsInViewCone(const MapCamera &camera, Vec3 position) {
	// GetAngleVectors: the engine's AngleVectors, pitch angles[0], yaw angles[1].
	Vec3 viewDirection = Forward(camera.angles[0], camera.angles[1]);
	Vec3 toPosition = NativeNormalizeVector(position - camera.origin);

	float halfAngle = camera.fov * 0.5f * kCameraViewConeShare;
	return Dot(viewDirection, toPosition) >= Cosine(PawnDegToRad(halfAngle));
}

bool HasLineOfSight(const World &world, Vec3 from, Vec3 to) {
	return !world.TraceRay(from, to, Mask::Visible).hit;
}

Cameras::Cameras(const MapInfo &map) : cameras_(map.cameras) {
	for (MapCamera &camera : cameras_) {
		if (camera.fov <= 0.0f) {
			camera.fov = kCameraDefaultFov;
		}
	}
}

bool Cameras::Get(int index, MapCamera &camera) const {
	if (index < 0 || index >= Count()) {
		return false;
	}
	camera = cameras_[static_cast<size_t>(index)];
	return true;
}

int Cameras::FindWithLineOfSight(const World &world, Vec3 position, int preferredPoint) const {
	int best = -1;
	bool bestPreferred = false;
	float bestDistance = 0.0f;

	for (int index = 0; index < Count(); index++) {
		const MapCamera &camera = cameras_[static_cast<size_t>(index)];
		if (!IsInViewCone(camera, position) || !HasLineOfSight(world, camera.origin, position)) {
			continue;
		}

		bool preferred = (preferredPoint != kNoPoint && camera.point == preferredPoint);
		float distance = Distance(camera.origin, position);

		if (best != -1 && bestPreferred && !preferred) {
			continue;
		}

		bool closer = (best == -1) || (preferred && !bestPreferred) || (distance < bestDistance);
		if (!closer) {
			continue;
		}

		best = index;
		bestPreferred = preferred;
		bestDistance = distance;
	}
	return best;
}

}  // namespace director
