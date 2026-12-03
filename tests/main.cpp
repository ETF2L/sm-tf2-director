// Copyright 2026 ETF2L Contributors, Dave
#include <cstring>

#include "test.h"

// Runs every test, or those whose name contains the first argument.
int main(int argc, char **argv) {
	const char *filter = argc > 1 ? argv[1] : nullptr;
	int failedTests = 0, ran = 0, skipped = 0;
	for (const test::Case &testCase : test::Cases()) {
		if (filter && !std::strstr(testCase.name, filter)) {
			continue;
		}
		test::State &state = test::Current();
		int failuresBefore = state.failures;
		state.skipped = false;
		std::printf("%s\n", testCase.name);
		try {
			testCase.body();
		} catch (const test::Stop &) {
		}
		ran++;
		skipped += state.skipped ? 1 : 0;
		failedTests += state.failures > failuresBefore ? 1 : 0;
	}
	std::printf("%d checks in %d tests (%d skipped), %d failed\n", test::Current().checks, ran, skipped, failedTests);
	return failedTests == 0 ? 0 : 1;
}
