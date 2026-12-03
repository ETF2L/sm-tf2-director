// Copyright 2026 ETF2L Contributors, Dave
//
// The command line of one command: positional arguments and options, given as
// `--name value`, `--name=value` or a flag `--name`.
#pragma once

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace lab {

// The options a command takes. Short names (`-o`) map to long ones.
struct OptionSpec {
	std::set<std::string> flags;   // take no value
	std::set<std::string> values;  // take one value
	std::map<std::string, std::string> shortNames;  // "o" -> "output"
};

class Args {
public:
	// Throws LabError on an unknown option or a missing value.
	static Args Parse(const std::vector<std::string> &words, const OptionSpec &spec);

	bool Has(const std::string &flag) const { return flags_.count(flag) > 0; }
	std::optional<std::string> Value(const std::string &name) const;
	// The option's value as a number, the fallback without it; throws
	// LabError when it is no number.
	double Number(const std::string &name, double fallback) const;
	const std::vector<std::string> &Positional() const { return positional_; }

private:
	std::set<std::string> flags_;
	std::map<std::string, std::string> values_;
	std::vector<std::string> positional_;
};

}  // namespace lab
