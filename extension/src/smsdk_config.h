// Copyright 2026 ETF2L Contributors, Dave
//
// SourceMod extension configuration of tf2director.
#ifndef _INCLUDE_SOURCEMOD_EXTENSION_CONFIG_H_
#define _INCLUDE_SOURCEMOD_EXTENSION_CONFIG_H_

#define SMEXT_CONF_NAME			"TF2 Director"
#define SMEXT_CONF_DESCRIPTION	"A SourceTV director for TF2: cut policy and camera rigs as a C++ library"
#define SMEXT_CONF_VERSION		"1.0.0"
#define SMEXT_CONF_AUTHOR		"ETF2L Contributors, Dave"
#define SMEXT_CONF_URL			"https://github.com/etf2l/sm-tf2-director"
#define SMEXT_CONF_LOGTAG		"TF2DIRECTOR"
#define SMEXT_CONF_LICENSE		"GPL"
#define SMEXT_CONF_DATESTRING	__DATE__

#define SMEXT_LINK(name) SDKExtension *g_pExtensionIface = name;

// The natives' test build (extension/tests/, run by sm-runner's smrunner,
// which has no engine and loads no Metamod:Source plugin) defines
// TF2DIRECTOR_OPEN_WORLD: it loads as a plain SourceMod extension, and its
// traces run through an open world. The game server's build always loads
// through Metamod:Source and traces with the engine.
#if !defined TF2DIRECTOR_OPEN_WORLD
#define SMEXT_CONF_METAMOD
#define SMEXT_ENABLE_GAMEHELPERS
#endif

#define SMEXT_ENABLE_PLUGINSYS

#endif // _INCLUDE_SOURCEMOD_EXTENSION_CONFIG_H_
