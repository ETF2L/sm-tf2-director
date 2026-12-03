// Copyright 2026 ETF2L Contributors, Dave
#include "director/bsp/entities.h"

#include <cctype>
#include <cstdlib>

namespace director::bsp {

namespace {

enum class TokenKind { End, Open, Close, Text };

struct Token {
	TokenKind kind = TokenKind::End;
	std::string text;
};

// The game's MapEntity_ParseToken: whitespace and `//` comments are skipped,
// strings are quoted without escapes, braces stand alone, anything else is a
// bare word.
class Tokenizer {
public:
	explicit Tokenizer(const std::string &text) : text_(text) {}

	Token Next() {
		SkipSpaceAndComments();
		if (position_ >= text_.size()) {
			return {};
		}
		char c = text_[position_];
		if (c == '{' || c == '}') {
			position_++;
			return {c == '{' ? TokenKind::Open : TokenKind::Close, std::string(1, c)};
		}
		if (c == '"') {
			size_t close = text_.find('"', position_ + 1);
			size_t end = close == std::string::npos ? text_.size() : close;
			Token token{TokenKind::Text, text_.substr(position_ + 1, end - position_ - 1)};
			position_ = close == std::string::npos ? end : close + 1;
			return token;
		}
		size_t start = position_;
		while (position_ < text_.size() && !IsSpace(text_[position_]) && text_[position_] != '{' &&
		       text_[position_] != '}' && text_[position_] != '"') {
			position_++;
		}
		return {TokenKind::Text, text_.substr(start, position_ - start)};
	}

private:
	static bool IsSpace(char c) { return static_cast<unsigned char>(c) <= ' '; }

	void SkipSpaceAndComments() {
		while (position_ < text_.size()) {
			if (IsSpace(text_[position_])) {
				position_++;
				continue;
			}
			if (text_.compare(position_, 2, "//") == 0) {
				size_t newline = text_.find('\n', position_);
				position_ = newline == std::string::npos ? text_.size() : newline + 1;
				continue;
			}
			return;
		}
	}

	const std::string &text_;
	size_t position_ = 0;
};

}  // namespace

bool EqualsIgnoreCase(const std::string &a, const std::string &b) {
	if (a.size() != b.size()) {
		return false;
	}
	for (size_t i = 0; i < a.size(); i++) {
		if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) {
			return false;
		}
	}
	return true;
}

std::optional<std::string> Entity::Get(const std::string &key) const {
	for (const auto &[name, value] : properties_) {
		if (EqualsIgnoreCase(name, key)) {
			return value;
		}
	}
	return std::nullopt;
}

bool Entity::IsClass(const std::string &className) const { return EqualsIgnoreCase(ClassName(), className); }

// UTIL_StringToVector: components the text lacks are 0.
std::optional<Vec3> Entity::GetVector(const std::string &key) const {
	std::optional<std::string> value = Get(key);
	if (!value) {
		return std::nullopt;
	}
	Vec3 vector;
	const char *cursor = value->c_str();
	for (int axis = 0; axis < 3; axis++) {
		char *end = nullptr;
		float component = std::strtof(cursor, &end);
		if (end == cursor) {
			break;
		}
		vector[axis] = component;
		cursor = end;
	}
	return vector;
}

// atof, as the game reads float keys.
std::optional<float> Entity::GetFloat(const std::string &key) const {
	std::optional<std::string> value = Get(key);
	if (!value) {
		return std::nullopt;
	}
	return static_cast<float>(std::atof(value->c_str()));
}

// atoi, as the game reads integer keys.
std::optional<int> Entity::GetInt(const std::string &key) const {
	std::optional<std::string> value = Get(key);
	if (!value) {
		return std::nullopt;
	}
	return std::atoi(value->c_str());
}

Result<std::vector<Entity>> ParseEntities(const std::string &text) {
	auto entities = std::make_unique<std::vector<Entity>>();
	Tokenizer tokenizer(text);
	for (Token token = tokenizer.Next(); token.kind != TokenKind::End; token = tokenizer.Next()) {
		if (token.kind != TokenKind::Open) {
			return {nullptr, "entity " + std::to_string(entities->size()) + " does not start with {"};
		}
		std::vector<std::pair<std::string, std::string>> properties;
		for (;;) {
			Token key = tokenizer.Next();
			if (key.kind == TokenKind::Close) {
				break;
			}
			Token value = tokenizer.Next();
			if (key.kind != TokenKind::Text || value.kind != TokenKind::Text) {
				return {nullptr, "entity " + std::to_string(entities->size()) + " has a broken key or value"};
			}
			properties.emplace_back(std::move(key.text), std::move(value.text));
		}
		entities->emplace_back(std::move(properties));
	}
	return {std::move(entities), ""};
}

}  // namespace director::bsp
