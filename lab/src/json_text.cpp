// Copyright 2026 ETF2L Contributors, Dave
#include "lab/json_text.h"

#include <cstdlib>

#include "lab/error.h"

namespace lab {

std::string JsonText(const yyjson_mut_doc *doc, bool pretty) {
	yyjson_write_flag flags = YYJSON_WRITE_ESCAPE_UNICODE;
	if (pretty) {
		flags |= YYJSON_WRITE_PRETTY_TWO_SPACES;
	}
	size_t length = 0;
	yyjson_write_err error;
	char *text = yyjson_mut_write_opts(doc, flags, nullptr, &length, &error);
	if (!text) {
		throw LabError(std::string("cannot write JSON: ") + error.msg);
	}
	std::string json(text, length);
	std::free(text);
	return json;
}

}  // namespace lab
