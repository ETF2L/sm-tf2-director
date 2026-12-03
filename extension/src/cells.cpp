// Copyright 2026 ETF2L Contributors, Dave

#include "cells.h"

#include <cstring>

namespace tf2director {

namespace {

director::Vec3 ReadVec3(const cell_t *cells)
{
	return director::Vec3{sp_ctof(cells[0]), sp_ctof(cells[1]), sp_ctof(cells[2])};
}

std::string ReadChars(const cell_t *cells, int length)
{
	const char *chars = reinterpret_cast<const char *>(cells);
	return std::string(chars, strnlen(chars, static_cast<size_t>(length)));
}

} // namespace

void WriteVec3(director::Vec3 vector, cell_t *cells)
{
	cells[0] = sp_ftoc(vector.x);
	cells[1] = sp_ftoc(vector.y);
	cells[2] = sp_ftoc(vector.z);
}

void WriteChars(const std::string &text, int length, cell_t *cells)
{
	char *chars = reinterpret_cast<char *>(cells);
	size_t copied = text.size() < static_cast<size_t>(length - 1) ? text.size() : static_cast<size_t>(length - 1);
	memcpy(chars, text.data(), copied);
	memset(chars + copied, 0, static_cast<size_t>(length) - copied);
}

// enum struct PlayerSample: tick, origin[3], health, team, class, alive,
// healers, uberCharge, angles[2], onGround.
director::PlayerSample ReadPlayerSample(const cell_t *cells)
{
	director::PlayerSample sample;
	sample.tick = cells[0];
	sample.origin = ReadVec3(&cells[1]);
	sample.health = cells[4];
	sample.team = cells[5];
	sample.playerClass = cells[6];
	sample.alive = cells[7] != 0;
	sample.healers = cells[8];
	sample.uberCharge = sp_ctof(cells[9]);
	sample.angles[0] = sp_ctof(cells[10]);
	sample.angles[1] = sp_ctof(cells[11]);
	sample.onGround = cells[12] != 0;
	return sample;
}

// enum struct ObjectiveSample: tick, contestedPoint, frontlinePoint,
// roundActive, owners[MAX_CONTROL_POINTS], cappingTeams[MAX_CONTROL_POINTS].
director::ObjectiveSample ReadObjectiveSample(const cell_t *cells)
{
	director::ObjectiveSample sample;
	sample.tick = cells[0];
	sample.contestedPoint = cells[1];
	sample.frontlinePoint = cells[2];
	sample.roundActive = cells[3] != 0;
	for (int index = 0; index < director::kMaxControlPoints; index++) {
		sample.owners[index] = cells[4 + index];
		sample.cappingTeams[index] = cells[4 + director::kMaxControlPoints + index];
	}
	return sample;
}

void WriteObjectiveSample(const director::ObjectiveSample &sample, cell_t *cells)
{
	cells[0] = sample.tick;
	cells[1] = sample.contestedPoint;
	cells[2] = sample.frontlinePoint;
	cells[3] = sample.roundActive ? 1 : 0;
	for (int index = 0; index < director::kMaxControlPoints; index++) {
		cells[4 + index] = sample.owners[index];
		cells[4 + director::kMaxControlPoints + index] = sample.cappingTeams[index];
	}
}

// enum struct MapCamera: entity, origin[3], angles[3], fov, point, welcome.
director::MapCamera ReadMapCamera(const cell_t *cells)
{
	director::MapCamera camera;
	camera.entity = cells[0];
	camera.origin = ReadVec3(&cells[1]);
	camera.angles = ReadVec3(&cells[4]);
	camera.fov = sp_ctof(cells[7]);
	camera.point = cells[8];
	camera.welcome = cells[9] != 0;
	return camera;
}

void WriteMapCamera(const director::MapCamera &camera, cell_t *cells)
{
	cells[0] = camera.entity;
	WriteVec3(camera.origin, &cells[1]);
	WriteVec3(camera.angles, &cells[4]);
	cells[7] = sp_ftoc(camera.fov);
	cells[8] = camera.point;
	cells[9] = camera.welcome ? 1 : 0;
}

// enum struct Shot: kind, target, target2, position[3], angles[3], fov, rig,
// duration, reason[SHOT_REASON_LENGTH].
director::Shot ReadShot(const cell_t *cells)
{
	director::Shot shot;
	shot.kind = static_cast<director::ShotKind>(cells[0]);
	shot.target = cells[1];
	shot.target2 = cells[2];
	shot.position = ReadVec3(&cells[3]);
	shot.angles = ReadVec3(&cells[6]);
	shot.fov = sp_ctof(cells[9]);
	shot.rig = cells[10];
	shot.duration = sp_ctof(cells[11]);
	shot.reason = ReadChars(&cells[12], kShotReasonLength);
	return shot;
}

void WriteShot(const director::Shot &shot, cell_t *cells)
{
	cells[0] = static_cast<cell_t>(shot.kind);
	cells[1] = shot.target;
	cells[2] = shot.target2;
	WriteVec3(shot.position, &cells[3]);
	WriteVec3(shot.angles, &cells[6]);
	cells[9] = sp_ftoc(shot.fov);
	cells[10] = shot.rig;
	cells[11] = sp_ftoc(shot.duration);
	WriteChars(shot.reason, kShotReasonLength, &cells[12]);
}

// enum struct Broadcast: isFixed, target1, target2, distance, phi, theta,
// inEye, position[3], angles[3], fov, target.
void WriteBroadcast(const director::Broadcast &broadcast, cell_t *cells)
{
	cells[0] = broadcast.isFixed ? 1 : 0;
	cells[1] = broadcast.target1;
	cells[2] = broadcast.target2;
	cells[3] = broadcast.distance;
	cells[4] = broadcast.phi;
	cells[5] = broadcast.theta;
	cells[6] = broadcast.inEye ? 1 : 0;
	WriteVec3(broadcast.position, &cells[7]);
	WriteVec3(broadcast.angles, &cells[10]);
	cells[13] = sp_ftoc(broadcast.fov);
	cells[14] = broadcast.target;
}

// enum struct ShotOnAir: camera, score, eventTick, startTick, endTick.
void WriteShotOnAir(const director::CurrentShot &current, cell_t *cells)
{
	cells[0] = current.camera;
	cells[1] = sp_ftoc(current.score);
	cells[2] = current.eventTick;
	cells[3] = current.startTick;
	cells[4] = current.endTick;
}

// enum struct DirectorReplay: firstTick, lastTick, facts, samples,
// objectives, cuts, rigSamples, map[64].
void WriteReplayRun(const director::ReplayRun &run, cell_t *cells)
{
	cells[0] = run.info.firstTick;
	cells[1] = run.info.lastTick;
	cells[2] = run.info.facts;
	cells[3] = run.info.samples;
	cells[4] = run.info.objectives;
	cells[5] = run.cuts;
	cells[6] = run.rigSamples;
	WriteChars(run.info.map, kReplayMapLength, &cells[7]);
}

} // namespace tf2director
