// Copyright 2026 ETF2L Contributors, Dave
//
// The settings of the SourcePawn director: the causal rigs only, which the
// golden replays and the parity tests are of.
#pragma once

#include "director/director.h"

inline director::Settings CausalSettings() {
	director::Settings settings;
	settings.plannedRigs = false;
	return settings;
}
