/**
 * Copyright 2026 ETF2L Contributors, Dave
 *
 * A plugin under test of test_boundary.sp: another plugin that drives the
 * director, so that the test can unload it and see its director go. The test
 * calls its public function; it does nothing on its own. It includes
 * tf2director.inc as a plugin does, the extension required, and loads on the
 * runner, which has no tf2 extension: the include requires no other.
 */
#pragma semicolon 1
#pragma newdecls required

#include <sourcemod>
#include <tf2director>

public Plugin myinfo = {
	name = "tf2director driver",
	author = "ETF2L Contributors, Dave",
	description = "Drives tf2director's director for its tests",
	version = "1.0.0",
	url = "https://github.com/etf2l/sm-tf2-director"
};

/** Resets the director, opens a timeline log and adds a fact to it. */
public void Driver_ResetAndOpenLog() {
	TF2Director_Reset("cp_driver", 0.015);
	TF2Director_OpenLog("driver-test.dem", 0, 0.0, 0.015, "cp_driver");
	TF2Director_AddFact(10, FactKind_RoundStart, 0, 0, 0, NO_POINT, 0);
}
