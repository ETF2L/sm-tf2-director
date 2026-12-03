// Copyright 2026 ETF2L Contributors, Dave
//
// A minimal test harness: TEST(name) registers a test, CHECK and CHECK_NEAR
// report failures without stopping the test, REQUIRE stops it. Tests that need
// files they cannot find call SKIP. main() is in tests/main.cpp.
#pragma once

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace test {

struct Case {
	const char *name;
	std::function<void()> body;
};

inline std::vector<Case> &Cases() {
	static std::vector<Case> cases;
	return cases;
}

struct Registrar {
	Registrar(const char *name, std::function<void()> body) { Cases().push_back({name, std::move(body)}); }
};

struct State {
	int checks = 0;
	int failures = 0;
	bool skipped = false;
};

inline State &Current() {
	static State state;
	return state;
}

struct Stop {};

inline void Fail(const char *file, int line, const std::string &what) {
	Current().failures++;
	std::printf("  FAIL %s:%d: %s\n", file, line, what.c_str());
}

}  // namespace test

#define TEST_CONCAT2(a, b) a##b
#define TEST_CONCAT(a, b) TEST_CONCAT2(a, b)
#define TEST(name)                                                                     \
	static void name();                                                                \
	static test::Registrar TEST_CONCAT(registrar_, name)(#name, name);                 \
	static void name()

#define CHECK(condition)                                                               \
	do {                                                                               \
		test::Current().checks++;                                                      \
		if (!(condition)) test::Fail(__FILE__, __LINE__, #condition);                  \
	} while (0)

#define CHECK_NEAR(actual, expected, tolerance)                                        \
	do {                                                                               \
		test::Current().checks++;                                                      \
		double test_a = (actual), test_e = (expected);                                 \
		if (!(std::fabs(test_a - test_e) <= (tolerance)))                              \
			test::Fail(__FILE__, __LINE__,                                             \
			           std::string(#actual " = ") + std::to_string(test_a) + ", expected " + \
			               std::to_string(test_e));                                    \
	} while (0)

#define REQUIRE(condition)                                                             \
	do {                                                                               \
		test::Current().checks++;                                                      \
		if (!(condition)) {                                                            \
			test::Fail(__FILE__, __LINE__, #condition);                                \
			throw test::Stop{};                                                        \
		}                                                                              \
	} while (0)

#define SKIP(why)                                                                      \
	do {                                                                               \
		std::printf("  SKIP %s\n", why);                                               \
		test::Current().skipped = true;                                                \
		return;                                                                        \
	} while (0)
