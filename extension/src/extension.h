// Copyright 2026 ETF2L Contributors, Dave
//
// The tf2director SourceMod extension: the ETF2L Director's cut policy and
// camera rigs (the director library of ../core) for the etf2l-director
// plugin, on the engine's traces. The natives are in natives.cpp.
//
// One plugin drives the director: the one that called TF2Director_Reset
// last. When it unloads, its director goes with it (the timeline log is
// closed), and every native but TF2Director_Reset is a native error until a
// plugin resets anew.
#ifndef TF2DIRECTOR_EXTENSION_H
#define TF2DIRECTOR_EXTENSION_H

#include "smsdk_ext.h"

#include <memory>

#include "director/world.h"
#include "live_director.h"

namespace tf2director {

class TF2Director : public SDKExtension, public IPluginsListener {
public:
#if defined SMEXT_CONF_METAMOD
	bool SDK_OnMetamodLoad(ISmmAPI *ismm, char *error, size_t maxlen, bool late) override;
#endif
	bool SDK_OnLoad(char *error, size_t maxlength, bool late) override;
	void SDK_OnUnload() override;

	void OnPluginUnloaded(IPlugin *plugin) override;

	LiveDirector &Live() { return live_; }
	// The world the director's traces go to; std::logic_error before the
	// extension loaded.
	const director::World &World() const;
	// The plugin that reset the director last, which drives it from now on.
	void SetDriver(IPlugin *plugin) { driver_ = plugin; }

private:
	// The world of this build: the engine's traces on a game server
	// (engine_attach.cpp), an open world in the natives' test build
	// (tests/open_world.cpp).
	std::unique_ptr<director::World> AttachWorld();

	std::unique_ptr<director::World> world_;
	LiveDirector live_;
	IPlugin *driver_ = nullptr;
};

extern TF2Director g_TF2Director;

// The natives of tf2director.inc.
extern const sp_nativeinfo_t kNatives[];

} // namespace tf2director

#endif // TF2DIRECTOR_EXTENSION_H
