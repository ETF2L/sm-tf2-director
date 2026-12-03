// Copyright 2026 ETF2L Contributors, Dave
//
// The one error the lab throws: a message for the user. main() prints it on
// stderr and exits with 1.
#pragma once

#include <stdexcept>
#include <string>

namespace lab {

class LabError : public std::runtime_error {
public:
	explicit LabError(const std::string &message) : std::runtime_error(message) {}
};

}  // namespace lab
