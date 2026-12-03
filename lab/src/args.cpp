// Copyright 2026 ETF2L Contributors, Dave
#include "lab/args.h"

#include <cmath>
#include <cstdlib>

#include "lab/error.h"

namespace lab {

namespace {

// The long name of an option word, empty for a positional argument.
std::string OptionName(const std::string &word, const OptionSpec &spec) {
	if (word.size() > 2 && word.compare(0, 2, "--") == 0) {
		return word.substr(2, word.find('=') == std::string::npos ? std::string::npos : word.find('=') - 2);
	}
	if (word.size() == 2 && word[0] == '-') {
		auto shortName = spec.shortNames.find(word.substr(1));
		if (shortName == spec.shortNames.end()) {
			throw LabError("unknown option " + word);
		}
		return shortName->second;
	}
	return "";
}

}  // namespace

Args Args::Parse(const std::vector<std::string> &words, const OptionSpec &spec) {
	Args args;
	for (size_t index = 0; index < words.size(); index++) {
		const std::string &word = words[index];
		std::string name = OptionName(word, spec);
		if (name.empty()) {
			args.positional_.push_back(word);
			continue;
		}
		size_t equals = word.find('=');
		bool hasInlineValue = word.compare(0, 2, "--") == 0 && equals != std::string::npos;
		if (spec.flags.count(name)) {
			if (hasInlineValue) {
				throw LabError("option --" + name + " takes no value");
			}
			args.flags_.insert(name);
			continue;
		}
		if (!spec.values.count(name)) {
			throw LabError("unknown option " + word);
		}
		if (hasInlineValue) {
			args.values_[name] = word.substr(equals + 1);
			continue;
		}
		if (index + 1 >= words.size()) {
			throw LabError("option --" + name + " needs a value");
		}
		args.values_[name] = words[++index];
	}
	return args;
}

std::optional<std::string> Args::Value(const std::string &name) const {
	auto value = values_.find(name);
	if (value == values_.end()) {
		return std::nullopt;
	}
	return value->second;
}

double Args::Number(const std::string &name, double fallback) const {
	std::optional<std::string> value = Value(name);
	if (!value) {
		return fallback;
	}
	char *end = nullptr;
	double number = std::strtod(value->c_str(), &end);
	if (value->empty() || *end != '\0' || !std::isfinite(number)) {
		throw LabError("option --" + name + " needs a number, not " + *value);
	}
	return number;
}

}  // namespace lab
