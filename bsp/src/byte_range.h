// Copyright 2026 ETF2L Contributors, Dave
//
// The bounds check every reader of this library runs before it touches a
// range of bytes it was told about by the file itself.
#pragma once

#include <cstdint>

namespace director::bsp::detail {

// Whether `length` bytes from `offset` lie within `size` bytes. Computed in
// uint64_t without a sum, so no offset or length a file declares can wrap it,
// whatever the width of size_t.
constexpr bool FitsIn(uint64_t offset, uint64_t length, uint64_t size) {
	return offset <= size && length <= size - offset;
}

}  // namespace director::bsp::detail
