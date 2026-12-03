// Copyright 2026 ETF2L Contributors, Dave
//
// The engine half of the extension's load on a game server: Metamod:Source
// gives the engine's IEngineTrace, without which the extension does not load,
// and the director's traces go to it (engine_world.cpp).

#include "extension.h"

#include <IEngineTrace.h>

#include "engine_world.h"

namespace tf2director {

namespace {

IEngineTrace *g_engineTrace = nullptr;

} // namespace

bool TF2Director::SDK_OnMetamodLoad(ISmmAPI *ismm, char *error, size_t maxlen, bool late)
{
	GET_V_IFACE_CURRENT(GetEngineFactory, g_engineTrace, IEngineTrace, INTERFACEVERSION_ENGINETRACE_SERVER);
	return true;
}

std::unique_ptr<director::World> TF2Director::AttachWorld()
{
	return std::make_unique<EngineWorld>(g_engineTrace);
}

} // namespace tf2director
