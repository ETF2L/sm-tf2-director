// Copyright 2026 ETF2L Contributors, Dave
//
// The entity lump: a list of `{ "key" "value" ... }` blocks.
//
// The tokens follow the game's MapEntity_ParseToken (quoted strings, braces,
// bare words, `//` comments).
#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "director/bsp/bsp_file.h"
#include "director/math.h"

namespace director::bsp {

// One map entity with its keys and values in lump order; keys may repeat
// (entity outputs do).
class Entity {
public:
	explicit Entity(std::vector<std::pair<std::string, std::string>> properties) : properties_(std::move(properties)) {}

	// The first value of the key, its case ignored as the game does.
	std::optional<std::string> Get(const std::string &key) const;
	std::string ClassName() const { return Get("classname").value_or(""); }
	bool IsClass(const std::string &className) const;
	// A value of three numbers such as origin or angles.
	std::optional<Vec3> GetVector(const std::string &key) const;
	std::optional<float> GetFloat(const std::string &key) const;
	std::optional<int> GetInt(const std::string &key) const;

private:
	std::vector<std::pair<std::string, std::string>> properties_;
};

Result<std::vector<Entity>> ParseEntities(const std::string &text);

// ASCII case-insensitive equality, as the game compares keys, class names and
// target names.
bool EqualsIgnoreCase(const std::string &a, const std::string &b);

}  // namespace director::bsp
