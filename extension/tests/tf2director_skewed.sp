/**
 * Copyright 2026 ETF2L Contributors, Dave
 *
 * A plugin under test of test_boundary.sp: it declares some of
 * tf2director.inc's natives as a plugin compiled against another version of
 * the include would (another argument count) and as a broken plugin could (an
 * int where an array or a string belongs), so that the test can see the
 * extension refuse each with a native error. The test calls its public
 * functions; it does nothing on its own.
 */
#pragma semicolon 1
#pragma newdecls required

#include <sourcemod>

public Plugin myinfo = {
	name = "tf2director skewed natives",
	author = "ETF2L Contributors, Dave",
	description = "tf2director's natives with other signatures, for its tests",
	version = "1.0.0",
	url = "https://github.com/etf2l/sm-tf2-director"
};

/** Far outside any plugin's memory. */
#define INVALID_ADDRESS 0x7FFFFFF0

// An older include without the detail argument.
native void TF2Director_AddFact(int tick, int kind, int actor, int affected, int amount, int point, int team);
// A newer include with an argument the extension does not know.
native void TF2Director_Reset(const char[] map, float tickInterval, int extra);
// Addresses passed as plain cells.
native int TF2Director_AddControlPoint(int position);
native bool TF2Director_OpenLog(int demoFilename, int tick, float delay, float tickInterval, int map);

public Extension __ext_tf2director = {
	name = "tf2director",
	file = "tf2director.ext",
	autoload = 0,
	required = 1,
};

public void Skewed_AddFactWithSevenArguments() {
	TF2Director_AddFact(10, 0, 1, 2, 0, -1, 2);
}

public void Skewed_ResetWithThreeArguments() {
	TF2Director_Reset("cp_test", 0.015, 0);
}

public void Skewed_AddControlPointAtAnInvalidAddress() {
	TF2Director_AddControlPoint(INVALID_ADDRESS);
}

public void Skewed_AddControlPointAtANegativeAddress() {
	TF2Director_AddControlPoint(-4);
}

public void Skewed_OpenLogWithAnInvalidString() {
	TF2Director_OpenLog(INVALID_ADDRESS, 0, 0.0, 0.015, INVALID_ADDRESS);
}
