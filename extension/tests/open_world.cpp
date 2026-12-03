// Copyright 2026 ETF2L Contributors, Dave
//
// The world of the natives' test build (TF2DIRECTOR_OPEN_WORLD, see
// smsdk_config.h): smrunner has no engine, so every trace runs free, as in
// the library's own tests. It stands in for engine_attach.cpp; everything
// else of the test build is the game server's code.

#include "extension.h"

namespace tf2director {

std::unique_ptr<director::World> TF2Director::AttachWorld()
{
	return std::make_unique<director::OpenWorld>();
}

} // namespace tf2director
