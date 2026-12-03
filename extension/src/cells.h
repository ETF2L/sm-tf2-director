// Copyright 2026 ETF2L Contributors, Dave
//
// The enum structs of tf2director.inc as the cells a plugin passes for an
// any[] parameter, and their conversion to and from the director library's
// types. Every field is one cell, a float array one cell per value, a char
// array its bytes packed four to a cell; the layouts here and in the include
// must change together, and every native checks the size it is given.
#ifndef TF2DIRECTOR_CELLS_H
#define TF2DIRECTOR_CELLS_H

#include <sp_vm_api.h>

#include <string>

#include "director/director.h"
#include "director/map.h"
#include "director/objective.h"
#include "director/replay.h"
#include "director/shots.h"
#include "director/snapshots.h"

namespace tf2director {

constexpr int kPlayerSampleCells = 13;
constexpr int kObjectiveSampleCells = 4 + 2 * director::kMaxControlPoints;
constexpr int kMapCameraCells = 10;
constexpr int kShotReasonLength = 32;  // SHOT_REASON_LENGTH
constexpr int kShotCells = 12 + kShotReasonLength / 4;
constexpr int kBroadcastCells = 15;
constexpr int kShotOnAirCells = 5;
constexpr int kReplayMapLength = 64;
constexpr int kReplayCells = 7 + kReplayMapLength / 4;

director::PlayerSample ReadPlayerSample(const cell_t *cells);
director::ObjectiveSample ReadObjectiveSample(const cell_t *cells);
void WriteObjectiveSample(const director::ObjectiveSample &sample, cell_t *cells);
director::MapCamera ReadMapCamera(const cell_t *cells);
void WriteMapCamera(const director::MapCamera &camera, cell_t *cells);
director::Shot ReadShot(const cell_t *cells);
void WriteShot(const director::Shot &shot, cell_t *cells);
void WriteBroadcast(const director::Broadcast &broadcast, cell_t *cells);
void WriteShotOnAir(const director::CurrentShot &current, cell_t *cells);
void WriteReplayRun(const director::ReplayRun &run, cell_t *cells);
void WriteVec3(director::Vec3 vector, cell_t *cells);

// A NUL terminated string of at most length - 1 bytes into a char array of
// length bytes at cells.
void WriteChars(const std::string &text, int length, cell_t *cells);

} // namespace tf2director

#endif // TF2DIRECTOR_CELLS_H
