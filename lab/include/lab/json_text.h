// Copyright 2026 ETF2L Contributors, Dave
//
// JSON documents of the lab and their text.
#pragma once

#include <string>

#include "yyjson.h"

namespace lab {

// An owned mutable yyjson document.
class JsonDocument {
public:
	JsonDocument() : doc_(yyjson_mut_doc_new(nullptr)) {}
	~JsonDocument() { yyjson_mut_doc_free(doc_); }
	JsonDocument(const JsonDocument &) = delete;
	JsonDocument &operator=(const JsonDocument &) = delete;

	yyjson_mut_doc *Get() const { return doc_; }

private:
	yyjson_mut_doc *doc_;
};

// The document as ASCII JSON, pretty printed or compact. Throws LabError if
// yyjson cannot write it.
std::string JsonText(const yyjson_mut_doc *doc, bool pretty);

}  // namespace lab
