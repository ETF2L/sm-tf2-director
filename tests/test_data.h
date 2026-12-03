// Copyright 2026 ETF2L Contributors, Dave
//
// Where the tests find etf2l-director's recorded matches: the directories
// the build names (DIRECTOR_DEMOS_DIRECTORY and DIRECTOR_GOLDEN_DIRECTORY in
// CMakeLists.txt), each with a trailing slash.
#pragma once

#include <string>

#if !defined(DIRECTOR_DEMOS_DIRECTORY) || !defined(DIRECTOR_GOLDEN_DIRECTORY)
#error "the build defines DIRECTOR_DEMOS_DIRECTORY and DIRECTOR_GOLDEN_DIRECTORY (see CMakeLists.txt)"
#endif

namespace test {

// etf2l-director's server/demos: demostf/ and e2e-director.dem.
inline std::string DemosDirectory() { return std::string(DIRECTOR_DEMOS_DIRECTORY) + "/"; }

// The golden matches the causal suite replays.
inline std::string GoldenDirectory() { return std::string(DIRECTOR_GOLDEN_DIRECTORY) + "/"; }

}  // namespace test
