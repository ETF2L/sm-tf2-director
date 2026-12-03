// Copyright 2026 ETF2L Contributors, Dave
#include "director/candidates.h"

namespace director {

void Candidate::SetPlayer(ShotKind kind, int target, int target2, float duration, float score, int eventTick,
                          const std::string &reason) {
	this->kind = kind;
	this->target = target;
	this->target2 = target2;
	this->camera = kNoCamera;
	this->rig = kNoRig;
	this->duration = duration;
	this->score = score;
	this->eventTick = eventTick;
	this->reason = reason;
}

void Candidate::SetRig(int rig, int target, float duration, float score, int eventTick, const std::string &reason) {
	SetPlayer(ShotKind::Rig, target, 0, duration, score, eventTick, reason);
	this->rig = rig;
}

void Candidate::SetCamera(int camera, int target, float duration, float score, int eventTick,
                          const std::string &reason) {
	this->kind = ShotKind::Fixed;
	this->target = target;
	this->target2 = 0;
	this->camera = camera;
	this->rig = kNoRig;
	this->duration = duration;
	this->score = score;
	this->eventTick = eventTick;
	this->reason = reason;
}

void Candidate::SetComputedCamera(Vec3 position, Vec3 angles, int target, float duration, float score, int eventTick,
                                  const std::string &reason) {
	SetCamera(kComputedCamera, target, duration, score, eventTick, reason);
	this->position = position;
	this->angles = angles;
}

bool Candidate::SameView(ShotKind kind, int target, int camera, int rig, Vec3 position) const {
	if (this->kind != kind) {
		return false;
	}
	if (this->kind == ShotKind::Rig) {
		return this->rig == rig;
	}
	if (this->target != target || this->camera != camera) {
		return false;
	}
	if (this->camera != kComputedCamera) {
		return true;
	}
	return Distance(this->position, position) <= kSameComputedCameraDistance;
}

int FindCameraForPoint(const Cameras &cameras, const World &world, const ControlPointState &point) {
	Vec3 lookAt = point.position;
	lookAt.z += kPointLookHeight;
	return cameras.FindWithLineOfSight(world, lookAt, point.index);
}

bool IsKnownAt(const Snapshots &snapshots, int client, int tick) {
	PlayerSample sample;
	return client > 0 && client <= kMaxPlayers && snapshots.GetAt(client, tick, sample);
}

bool IsAliveAt(const Snapshots &snapshots, int client, int tick) {
	PlayerSample sample;
	return client > 0 && client <= kMaxPlayers && snapshots.GetAt(client, tick, sample) && sample.alive;
}

bool IsMedicAt(const Snapshots &snapshots, int client, int tick) {
	PlayerSample sample;
	return client > 0 && client <= kMaxPlayers && snapshots.GetAt(client, tick, sample) &&
	       sample.playerClass == kClassMedic;
}

int SecondsToTicks(float seconds, float tickInterval) {
	return RoundToCeil(seconds / tickInterval);
}

bool IsStale(int eventTick, int broadcastTick, float tailSeconds, float tickInterval) {
	return eventTick + SecondsToTicks(tailSeconds, tickInterval) <= broadcastTick;
}

bool IsTooLate(int eventTick, int broadcastTick, float latestLeadSeconds, float tickInterval) {
	return eventTick - SecondsToTicks(latestLeadSeconds, tickInterval) < broadcastTick;
}

float TicksToSecondsAhead(int tick, int broadcastTick, float tickInterval) {
	if (tick <= broadcastTick) {
		return 0.0f;
	}
	return static_cast<float>(tick - broadcastTick) * tickInterval;
}

}  // namespace director
