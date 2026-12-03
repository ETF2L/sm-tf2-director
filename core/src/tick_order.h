// Copyright 2026 ETF2L Contributors, Dave
//
// The tick order every store of the library keeps (internal): records with a
// `tick` member in a vector, sorted by tick, records of the same tick in the
// order they arrived.
#pragma once

#include <algorithm>
#include <vector>

namespace director {
namespace detail {

// Index of the first record at or after tick, or the size if there is none
// (the stores' binary search: std::lower_bound over the ticks).
template <typename Record>
int FirstIndexAtOrAfter(const std::vector<Record> &records, int tick) {
	auto found = std::lower_bound(records.begin(), records.end(), tick,
	                              [](const Record &record, int value) { return record.tick < value; });
	return static_cast<int>(found - records.begin());
}

// Adds a record in tick order: appended when it is not older than the last
// (the game delivers events in order, so this is the rule), else inserted
// after every record of its tick or older, so records of one tick keep
// their arrival order.
template <typename Record>
void InsertInTickOrder(std::vector<Record> &records, const Record &record) {
	if (records.empty() || records.back().tick <= record.tick) {
		records.push_back(record);
		return;
	}
	auto after = std::upper_bound(records.begin(), records.end(), record.tick,
	                              [](int value, const Record &other) { return value < other.tick; });
	records.insert(after, record);
}

}  // namespace detail
}  // namespace director
