// Copyright 2026 ETF2L Contributors, Dave
//
// The bake: a SourceTV demo written again with a director's cut in it, so
// that a TF2 client playing it with spec_autodirector 1 shows the cut on
// moving camera rigs.
//
// - Each baked rig gets a camera and a look entity as the plugin spawns them
//   (rigs.inc's SpawnRigEntity: a prop_dynamic_override of the rig model,
//   not solid, without shadows, render mode 1 with alpha 0, so invisible but
//   drawn, which the client needs to interpolate it). They are entities of
//   the demo's CDynamicProp class at indices no entity message of the demo
//   can name (from its largest max_entries on: a message also deletes
//   server entities it never sent), entering with the demo's first entity
//   message (and every full update) and kept to the end. Every packet frame moves them to the rig's
//   place at the frame's server tick (RigTrack), a view height lower as the
//   plugin's MoveRigEntity does, with the simulation time of the players the
//   plugin gives them (RigSimulationTime: a follow rig on air its player's,
//   else the newest player's), encoded as SendProxy_SimulationTime does.
//   The entries are appended to the demo's own SVC_PacketEntities messages;
//   every other bit of them is copied.
// - Each event of the cut becomes an svc_GameEvent in a packet frame of its
//   own right after the demo's frames of its demo tick, repeating the
//   command info and sequence numbers of the packet before, as
//   tf2-demo-add-data's InsertEvents puts events in.
// - Everything else is copied byte for byte, the director events of a demo
//   recorded with a director running among it: those stay where they are,
//   and a client plays them as well. The header's frame count and signon
//   length follow.
#pragma once

#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <vector>

#include "lab/cut_events.h"
#include "lab/log_file.h"
#include "lab/rig_track.h"

namespace lab {

// The model the plugin's rig entities have (rig_types.inc RIG_MODEL).
constexpr const char *kRigModel = "models/items/ammopack_small.mdl";
// The server class of prop_dynamic_override in Team Fortress 2's demos.
constexpr const char *kRigClass = "CDynamicProp";

struct BakedRig {
	int rig = 0;
	RigEntities entities;
	RigTrack track;
};

struct BakePlan {
	std::vector<BakedRig> rigs;
	std::vector<CutEvent> events;
	std::vector<FollowSpan> follows;
	int shots = 0;  // the shot lines the events come from
};

struct BakePlanOptions {
	bool planned = false;  // bake every planned rig with poses, not only those shots are on
	int lastTick = std::numeric_limits<int>::max();  // shots and rig moves after it are left out
	int firstEntity = 0;   // the rigs' entities from here on
};

// The plan of a replay output: every rig a shot is on (and with planned rigs
// every planned rig with poses) with its poses up to lastTick, the shots up
// to lastTick as events. LabError for a rig without poses.
BakePlan PlanBake(const LogFile &replay, const BakePlanOptions &options);

// The first tick of a replay output's rig and shot lines; LabError without.
int FirstTickOf(const LogFile &replay);

// What the bake needs to know of a demo before it writes it.
struct DemoLayout {
	int highestEntity = -1;         // the highest entity index the demo's entity messages can name
	std::vector<FrameTick> frames;  // its packet frames with entities, ascending
	int modelIndex = -1;            // kRigModel in the modelprecache table, -1 without
};

// Parses the demo once; LabError when it cannot be read.
DemoLayout ScanDemo(const std::vector<uint8_t> &demo);

// The entities of the rigs, two each from firstEntity on in the rigs' order.
std::map<int, RigEntities> AssignRigEntities(const std::vector<int> &rigs, int firstEntity);

// An event with the demo tick it goes into.
struct PlacedEvent {
	int demoTick = 0;
	director::Broadcast broadcast;
};

// The events at the demo ticks of their broadcast ticks, in order.
std::vector<PlacedEvent> PlaceEvents(const std::vector<CutEvent> &events, const std::vector<FrameTick> &frames);

struct BakeResult {
	std::vector<uint8_t> demo;
	int framesChanged = 0;
	int framesInserted = 0;
	int eventsInserted = 0;
	int entityEntries = 0;  // the rig entities' entries written
};

// Writes the demo with the plan in it; LabError when the demo lacks the rig
// class, model, the director events or free entity indices, or a rig entity
// sits at an index the demo uses.
BakeResult BakeDemo(const std::vector<uint8_t> &demo, const BakePlan &plan, const DemoLayout &layout);

// What the check of a baked demo found.
struct BakeCheck {
	int frames = 0;          // frames of the original compared
	int rigSamples = 0;      // rig entity positions checked
	double maxOriginError = 0.0;  // units
	int events = 0;          // director events found where they belong
};

// Parses the baked demo back next to the original and compares them frame by
// frame: every frame parses, the original's entity changes and game events
// are all there unchanged, the rig entities exist with their class and model
// at their places, and exactly the plan's events are in, at their demo ticks.
// A director event frame of the original's own is compared as one of its
// frames, not taken for one of the plan's. LabError with the first
// difference.
BakeCheck CheckBakedDemo(const std::vector<uint8_t> &original, const std::vector<uint8_t> &baked,
                         const BakePlan &plan, const DemoLayout &layout);

// The entity's simulation time as SendProxy_SimulationTime sends it
// (baseentity.cpp) at server tick `now` for a simulation at `simulationTick`.
int SimulationTimeValue(int simulationTick, int now, int entity);
// The tick RecvProxy_SimulationTime (c_baseentity.cpp) reads from it.
int SimulationTickOf(int value, int now, int entity);

// The bytes of a file; LabError when it cannot be read.
std::vector<uint8_t> ReadBinaryFile(const std::string &path);
void WriteBinaryFile(const std::string &path, const std::vector<uint8_t> &bytes);

}  // namespace lab
