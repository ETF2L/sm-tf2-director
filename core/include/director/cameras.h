// Copyright 2026 ETF2L Contributors, Dave
//
// Map cameras (cameras.inc): the map's enabled info_observer_point entities
// with the control point each one belongs to, from MapInfo, and which of them
// sees a position.
#pragma once

#include <vector>

#include "director/map.h"
#include "director/math.h"
#include "director/world.h"

namespace director {

constexpr float kCameraDefaultFov = 90.0f;  // CAMERA_DEFAULT_FOV
// A camera shows a point when it lies within this share of half its field of
// view from the view's center (a 90 degree camera: 27 degrees, inside the
// vertical field of view of a 16:9 screen too).
constexpr float kCameraViewConeShare = 0.6f;  // CAMERA_VIEW_CONE_SHARE

// True if position lies well inside the camera's field of view: an observer
// point's angles are fixed, so a camera with a line of sight that looks
// elsewhere shows a wall.
bool IsInViewCone(const MapCamera &camera, Vec3 position);

// True if nothing of the world blocks the sight from from to to
// (Cameras_HasLineOfSight, MASK_VISIBLE).
bool HasLineOfSight(const World &world, Vec3 from, Vec3 to);

class Cameras {
public:
	// The map's cameras in their order; a field of view of 0 or less becomes
	// kCameraDefaultFov, as Cameras_Load reads it.
	explicit Cameras(const MapInfo &map);

	int Count() const { return static_cast<int>(cameras_.size()); }
	// Returns false for an index outside 0 to Count() - 1.
	bool Get(int index, MapCamera &camera) const;
	// The nearest camera that can see position within its fixed view. Cameras
	// associated with preferredPoint win over others regardless of distance.
	// Returns the camera index or -1 if no camera has a line of sight.
	int FindWithLineOfSight(const World &world, Vec3 position, int preferredPoint) const;

private:
	std::vector<MapCamera> cameras_;
};

}  // namespace director
