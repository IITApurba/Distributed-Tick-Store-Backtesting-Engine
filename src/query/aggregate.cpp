#include "tickstore/query/aggregate.hpp"

#include <algorithm>

namespace ts::query {
namespace {
// Floor division, so negative timestamps bucket correctly.
Timestamp bucket_start(Timestamp t, Timestamp width) {
    Timestamp q = t / width;
    if (t % width < 0) --q;
    return q * width;
}
}  // namespace

Result<std::vector<Bar>> make_bars(SymbolCursor& cursor, Timestamp width_ns) {
    if (width_ns <= 0) return Status::invalid("bar width must be positive");
    std::vector<Bar> bars;
    Event e;
    while (cursor.next(e)) {
        if (e.type() != EventType::kTrade) continue;
        const Timestamp start = bucket_start(e.ts, width_ns);
        if (bars.empty() || bars.back().start != start) {
            Bar bar;
            bar.start = start;
            bar.open = bar.high = bar.low = e.price;
            bars.push_back(bar);
        }
        Bar& b = bars.back();
        b.high = std::max(b.high, e.price);
        b.low = std::min(b.low, e.price);
        b.close = e.price;
        b.volume += e.qty;
        b.notional += e.price * static_cast<std::int64_t>(e.qty);
        ++b.trades;
    }
    TS_RETURN_IF_ERROR(cursor.status());
    return bars;
}

Result<ScanSummary> summarize(SymbolCursor& cursor) {
    ScanSummary s;
    Event e;
    while (cursor.next(e)) {
        if (s.events == 0) s.first_ts = e.ts;
        s.last_ts = e.ts;
        ++s.events;
        if (e.type() != EventType::kTrade) continue;
        if (s.trades == 0) s.min_trade = s.max_trade = e.price;
        s.min_trade = std::min(s.min_trade, e.price);
        s.max_trade = std::max(s.max_trade, e.price);
        ++s.trades;
        s.volume += e.qty;
    }
    TS_RETURN_IF_ERROR(cursor.status());
    return s;
}

}  // namespace ts::query
