/**
 * Copyright 2026 ETF2L Contributors, Dave
 *
 * The test that tf2director.inc can be used with the extension optional, run
 * with smrunner (sm-runner) without the extension:
 *
 *     smrunner test test_optional.smx --plugin tf2director_optional.smx
 */
#pragma semicolon 1
#pragma newdecls required

#include <sourcemod>
#include <smrunner>

public void Test_APluginWithTheExtensionOptionalLoadsWithoutIt() {
	Assert.NotEqual(GetExtensionFileStatus("tf2director.ext"), 1, "the extension must not run in this test");

	Handle plugin = FindPluginByFile("tf2director_optional.smx");
	Assert.True(plugin != null, "tf2director_optional.smx is loaded");
	Assert.Equal(GetPluginStatus(plugin), Plugin_Running);
}
