// Copyright 2026 ETF2L Contributors, Dave
#include "director/shots.h"

namespace director {

const char *ShotKindName(ShotKind kind) {
	switch (kind) {
		case ShotKind::FirstPerson:
			return "first_person";
		case ShotKind::Chase:
			return "chase";
		case ShotKind::Fixed:
			return "fixed";
		case ShotKind::Rig:
			return "rig";
	}
	return "";
}

void Shot::SetFirstPerson(int target, float duration, const std::string &reason) {
	Reset();
	this->kind = ShotKind::FirstPerson;
	this->target = target;
	this->duration = duration;
	this->reason = reason;
}

void Shot::SetChase(int target, int target2, float duration, const std::string &reason) {
	Reset();
	this->kind = ShotKind::Chase;
	this->target = target;
	this->target2 = target2;
	this->duration = duration;
	this->reason = reason;
}

void Shot::SetFixed(Vec3 position, Vec3 angles, float fov, int target, float duration, const std::string &reason) {
	Reset();
	this->kind = ShotKind::Fixed;
	this->position = position;
	this->angles = angles;
	this->fov = fov;
	this->target = target;
	this->duration = duration;
	this->reason = reason;
}

void Shot::SetRig(int rig, int target, float duration, const std::string &reason) {
	Reset();
	this->kind = ShotKind::Rig;
	this->rig = rig;
	this->target = target;
	this->duration = duration;
	this->reason = reason;
}

void Shot::Reset() {
	kind = ShotKind::FirstPerson;
	rig = -1;
	target = 0;
	target2 = 0;
	position = Vec3{};
	angles = Vec3{};
	fov = 90.0f;
	duration = 0.0f;
	reason.clear();
}

void Broadcast::SetChase(int target1, int target2, int distance, int phi, int theta, bool inEye) {
	this->isFixed = false;
	this->target1 = target1;
	this->target2 = target2;
	this->distance = distance;
	this->phi = phi;
	this->theta = theta;
	this->inEye = inEye;
}

void Broadcast::SetFixed(Vec3 position, Vec3 angles, float fov, int target) {
	this->isFixed = true;
	this->position = position;
	this->angles = angles;
	this->fov = fov;
	this->target = target;
}

int ShotBroadcasts(const Shot &shot, bool afterFixedShot, int modeResetTarget, int rigCamera, int rigLook,
                   ShotBroadcastList &broadcasts) {
	switch (shot.kind) {
		case ShotKind::FirstPerson:
			broadcasts[0].SetChase(shot.target, shot.target2, 0, 0, 0, true);
			return 1;
		case ShotKind::Chase:
			broadcasts[0].SetChase(shot.target, shot.target2, kChaseDistance, kChasePhi, kChaseTheta, false);
			return 1;
		case ShotKind::Rig:
			if (rigCamera <= 0 || rigLook <= 0) {
				return 0;
			}
			broadcasts[0].SetChase(rigCamera, rigLook, 0, 0, 0, false);
			return 1;
		case ShotKind::Fixed: {
			int count = 0;
			if (afterFixedShot && modeResetTarget > 0) {
				broadcasts[count++].SetChase(modeResetTarget, 0, kChaseDistance, kChasePhi, kChaseTheta, false);
			}
			broadcasts[count++].SetFixed(shot.position, shot.angles, shot.fov, shot.target);
			return count;
		}
	}
	return 0;
}

}  // namespace director
