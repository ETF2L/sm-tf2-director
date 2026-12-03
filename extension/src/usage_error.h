// Copyright 2026 ETF2L Contributors, Dave
//
// What a plugin did wrong: a native turns it into a native error with its
// text, which names the argument and what was expected.
#ifndef TF2DIRECTOR_USAGE_ERROR_H
#define TF2DIRECTOR_USAGE_ERROR_H

#include <stdexcept>

namespace tf2director {

class UsageError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

} // namespace tf2director

#endif // TF2DIRECTOR_USAGE_ERROR_H
