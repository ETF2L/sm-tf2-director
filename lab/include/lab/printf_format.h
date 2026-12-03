// Copyright 2026 ETF2L Contributors, Dave
//
// LAB_PRINTF_FORMAT(formatIndex, firstArgument): has GCC and Clang check
// the arguments of a printf-like function against its format string;
// nothing under MSVC, which has no such attribute.
#pragma once

#if defined(__GNUC__) || defined(__clang__)
#define LAB_PRINTF_FORMAT(formatIndex, firstArgument) __attribute__((format(printf, formatIndex, firstArgument)))
#else
#define LAB_PRINTF_FORMAT(formatIndex, firstArgument)
#endif
