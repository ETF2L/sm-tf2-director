// Copyright 2026 ETF2L Contributors, Dave

#include "extension.h"

#include <stdexcept>

namespace tf2director {

TF2Director g_TF2Director;

bool TF2Director::SDK_OnLoad(char *error, size_t maxlength, bool late)
{
	world_ = AttachWorld();
	sharesys->AddNatives(myself, kNatives);
	sharesys->RegisterLibrary(myself, "tf2director");
	plsys->AddPluginsListener(this);
	return true;
}

void TF2Director::SDK_OnUnload()
{
	plsys->RemovePluginsListener(this);
	live_ = LiveDirector{};
	driver_ = nullptr;
}

void TF2Director::OnPluginUnloaded(IPlugin *plugin)
{
	if (plugin != driver_)
		return;

	live_ = LiveDirector{};
	driver_ = nullptr;
}

const director::World &TF2Director::World() const
{
	if (!world_)
		throw std::logic_error("the extension has no world before it loaded");
	return *world_;
}

} // namespace tf2director

SMEXT_LINK(&tf2director::g_TF2Director);
