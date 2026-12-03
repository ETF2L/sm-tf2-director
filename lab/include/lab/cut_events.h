// Copyright 2026 ETF2L Contributors, Dave
//
// The cut of a replay output as the director events the plugin puts into a
// demo (etf2l-director's cinema.inc and shots.inc): every shot line becomes
// its broadcasts (ShotBroadcasts: a rig shot a chase on the rig's camera
// entity with its look entity as second target at distance 0, a fixed shot
// after a fixed shot a chase first, which resets the client's mode), each
// at the shot's broadcast tick, and goes into the demo frame of that tick.
#pragma once

#include <map>
#include <vector>

#include "director/shots.h"
#include "lab/log_file.h"

namespace lab {

// The two entities of a baked rig.
struct RigEntities {
	int camera = 0;
	int look = 0;
};

// One director event of the cut.
struct CutEvent {
	int broadcastTick = 0;
	director::Broadcast broadcast;
};

// The shot of a shot line (its kind name parsed; LabError for another).
director::Shot ShotOfEntry(const ShotEntry &entry);

// The events of the shots, in the order of their broadcast ticks. A rig shot
// needs its rig among `rigs` (LabError otherwise); modeResetTarget is the
// entity the chase before a fixed shot follows (the plugin's
// ModeResetTarget: the wide rig's camera).
std::vector<CutEvent> CutEvents(const std::vector<ShotEntry> &shots, const std::map<int, RigEntities> &rigs,
                                int modeResetTarget);

// A demo packet frame: its demo tick and the server tick it carries.
struct FrameTick {
	int demoTick = 0;
	int serverTick = 0;
};

// The demo tick an event of a broadcast tick goes into: that of the first
// frame whose server tick is the broadcast tick or later, else the last
// frame. The frames ascend; none is a LabError.
int DemoTickOf(int broadcastTick, const std::vector<FrameTick> &frames);

// The player a follow rig rides with while a shot on it is on air: the
// planned follow rig's target, a causal follow rig's own player.
struct FollowSpan {
	int fromTick = 0;  // the shot's broadcast tick, until the next shot
	int rig = 0;
	int subject = 0;
};

// The spans of the shots on follow rigs, with an end span (rig -1) for each
// other shot, ascending.
std::vector<FollowSpan> FollowSpans(const std::vector<ShotEntry> &shots);

// The player the rig follows on air at the tick, 0 when it is not on air or
// no follow rig.
int FollowSubjectAt(const std::vector<FollowSpan> &spans, int rig, int tick);

}  // namespace lab
