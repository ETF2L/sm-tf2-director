// Copyright 2026 ETF2L Contributors, Dave

#include "engine_world.h"

#include "smsdk_ext.h"

#include <IEngineTrace.h>
#include <bspflags.h>
#include <gametrace.h>

namespace tf2director {

namespace {

// Filter_WorldOnly: SourceMod gives a plugin's filter the entity as
// EntityToBCompatRef, and the plugin keeps entity 0.
class WorldOnlyFilter : public ITraceFilter {
public:
	bool ShouldHitEntity(IHandleEntity *entity, int contentsMask) override
	{
		return gamehelpers->EntityToBCompatRef(reinterpret_cast<CBaseEntity *>(entity)) == 0;
	}
	TraceType_t GetTraceType() const override { return TRACE_EVERYTHING; }
};

Vector ToVector(director::Vec3 vector)
{
	return Vector(vector.x, vector.y, vector.z);
}

director::Vec3 FromVector(const Vector &vector)
{
	return director::Vec3{vector.x, vector.y, vector.z};
}

unsigned int ContentsOf(director::Mask mask)
{
	return mask == director::Mask::Visible ? MASK_VISIBLE : MASK_SOLID_BRUSHONLY;
}

// TR_DidHit, TR_GetEndPosition and TR_GetPlaneNormal of a finished trace.
director::Trace ResultOf(const trace_t &trace)
{
	director::Trace result;
	result.hit = trace.DidHit();
	result.fraction = trace.fraction;
	result.end = FromVector(trace.endpos);
	result.normal = FromVector(trace.plane.normal);
	return result;
}

} // namespace

director::Trace EngineWorld::TraceRay(director::Vec3 start, director::Vec3 end, director::Mask mask) const
{
	Ray_t ray;
	ray.Init(ToVector(start), ToVector(end));
	trace_t trace;
	if (mask == director::Mask::Visible) {
		CTraceFilterHitAll hitAll;
		engineTrace_->TraceRay(ray, ContentsOf(mask), &hitAll, &trace);
	} else {
		WorldOnlyFilter worldOnly;
		engineTrace_->TraceRay(ray, ContentsOf(mask), &worldOnly, &trace);
	}
	return ResultOf(trace);
}

director::Trace EngineWorld::TraceHull(director::Vec3 start, director::Vec3 end, director::Vec3 mins,
                                       director::Vec3 maxs, director::Mask mask) const
{
	Ray_t ray;
	ray.Init(ToVector(start), ToVector(end), ToVector(mins), ToVector(maxs));
	trace_t trace;
	WorldOnlyFilter worldOnly;
	engineTrace_->TraceRay(ray, ContentsOf(mask), &worldOnly, &trace);
	return ResultOf(trace);
}

bool EngineWorld::PointOutsideWorld(director::Vec3 point) const
{
	return engineTrace_->PointOutsideWorld(ToVector(point));
}

} // namespace tf2director
