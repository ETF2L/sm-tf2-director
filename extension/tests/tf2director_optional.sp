/**
 * Copyright 2026 ETF2L Contributors, Dave
 *
 * The plugin under test of test_optional.sp: it includes tf2director.inc
 * with the extension optional, as the include's header says a plugin may,
 * and calls a native only when the extension runs.
 */
#pragma semicolon 1
#pragma newdecls required

#include <sourcemod>
#undef REQUIRE_EXTENSIONS
#include <tf2director>

public Plugin myinfo = {
	name = "tf2director optional",
	author = "ETF2L Contributors, Dave",
	description = "Uses tf2director's natives with the extension optional, for its tests",
	version = "1.0.0",
	url = "https://github.com/etf2l/sm-tf2-director"
};

public void OnPluginStart() {
	if (LibraryExists("tf2director")) {
		TF2Director_Reset("cp_test", GetTickInterval());
	}
}
