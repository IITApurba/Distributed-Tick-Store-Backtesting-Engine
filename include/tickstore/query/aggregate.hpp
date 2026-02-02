#pragma once
// OHLCV bars and summary statistics computed from a cursor.
#include <vector>

#include "tickstore/query/cursor.hpp"

namespace ts::query {

struct Bar {
    Timestamp start = 0;
    Price open = 0;
    Price high = 0;
    Price low = 0;
    Price close = 0;
    std::uint64_t volume = 0;
    std::int64_t notional = 0;  // sum of price * qty
    std::uint32_t trades = 0;

    Price vwap() const { return volume == 0 ? 0 : notional / static_cast<std::int64_t>(volume); }
};

// Buckets trades into bars of `width_ns`, aligned to the epoch.
Result<std::vector<Bar>> make_bars(SymbolCursor& cursor, Timestamp width_ns);

struct ScanSummary {
    std::uint64_t events = 0;
    std::uint64_t trades = 0;
    std::uint64_t volume = 0;
    Timestamp first_ts = 0;
    Timestamp last_ts = 0;
    Price min_trade = 0;
    Price max_trade = 0;
};

Result<ScanSummary> summarize(SymbolCursor& cursor);

}  // namespace ts::query
