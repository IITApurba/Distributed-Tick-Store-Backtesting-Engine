#pragma once
// As-of join: for every left event, the latest right event at or before its timestamp.
#include <functional>
#include <optional>
#include <string>

#include "tickstore/query/cursor.hpp"

namespace ts::query {

struct AsOfOptions {
    Timestamp tolerance_ns = kMaxTimestamp;  // ignore matches older than this
    bool allow_exact = true;                 // false: right.ts must be strictly earlier
};

struct AsOfRow {
    Event left;
    std::optional<Event> right;
};

using EventFilter = std::function<bool(const Event&)>;
using AsOfSink = std::function<void(const AsOfRow&)>;

struct AsOfStats {
    std::uint64_t left_rows = 0;
    std::uint64_t matched = 0;
};

// Single-pass merge of two time-ordered cursors.
Result<AsOfStats> asof_join(SymbolCursor& left, SymbolCursor& right, const AsOfOptions& options,
                            const EventFilter& left_filter, const EventFilter& right_filter,
                            const AsOfSink& sink);

// Vector form over sorted timestamp arrays; -1 marks no match.
std::vector<std::int64_t> asof_indices(std::span<const Timestamp> left,
                                       std::span<const Timestamp> right,
                                       const AsOfOptions& options = {});

}  // namespace ts::query
