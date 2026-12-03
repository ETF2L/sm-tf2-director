// Copyright 2026 ETF2L Contributors, Dave
//
// The director's World on a game server: the engine's traces, made as the
// plugin made them through SourceMod's natives (sdktools' trnatives.cpp).
//
// - TraceRay with Mask::SolidBrushOnly, and every TraceHull: the mask's
//   contents with the plugin's Filter_WorldOnly, which lets only entity 0
//   stop the trace: the world, static props included (TR_TraceRayFilter,
//   TR_TraceHullFilter).
// - TraceRay with Mask::Visible: MASK_VISIBLE without a filter, every entity
//   may stop it, as the map cameras' line of sight (TR_TraceRay).
// - PointOutsideWorld: IEngineTrace::PointOutsideWorld (TR_PointOutsideWorld).
#ifndef TF2DIRECTOR_ENGINE_WORLD_H
#define TF2DIRECTOR_ENGINE_WORLD_H

#include "director/world.h"

class IEngineTrace;

namespace tf2director {

class EngineWorld : public director::World {
public:
	explicit EngineWorld(IEngineTrace *engineTrace) : engineTrace_(engineTrace) {}

	director::Trace TraceRay(director::Vec3 start, director::Vec3 end, director::Mask mask) const override;
	director::Trace TraceHull(director::Vec3 start, director::Vec3 end, director::Vec3 mins, director::Vec3 maxs,
	                          director::Mask mask) const override;
	bool PointOutsideWorld(director::Vec3 point) const override;

private:
	IEngineTrace *engineTrace_;
};

} // namespace tf2director

#endif // TF2DIRECTOR_ENGINE_WORLD_H
