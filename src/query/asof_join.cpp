#include "tickstore/query/asof_join.hpp"

#include <algorithm>

namespace ts::query {
namespace {

bool eligible(Timestamp right, Timestamp left, bool allow_exact) {
    return allow_exact ? right <= left : right < left;
}

bool within(Timestamp right, Timestamp left, Timestamp tolerance) {
    // Unsigned difference cannot overflow; right <= left is already established.
    return static_cast<std::uint64_t>(left) - static_cast<std::uint64_t>(right) <=
           static_cast<std::uint64_t>(tolerance);
}

bool next_matching(SymbolCursor& cursor, const EventFilter& filter, Event& out) {
    while (cursor.next(out)) {
        if (!filter || filter(out)) return true;
    }
    return false;
}

}  // namespace

Result<AsOfStats> asof_join(SymbolCursor& left, SymbolCursor& right, const AsOfOptions& options,
                            const EventFilter& left_filter, const EventFilter& right_filter,
                            const AsOfSink& sink) {
    AsOfStats stats;
    std::optional<Event> current;
    Event pending;
    bool has_pending = next_matching(right, right_filter, pending);

    Event l;
    while (next_matching(left, left_filter, l)) {
        while (has_pending && eligible(pending.ts, l.ts, options.allow_exact)) {
            current = pending;
            has_pending = next_matching(right, right_filter, pending);
        }
        AsOfRow row{l, std::nullopt};
        if (current && within(current->ts, l.ts, options.tolerance_ns)) {
            row.right = current;
            ++stats.matched;
        }
        ++stats.left_rows;
        sink(row);
    }
    TS_RETURN_IF_ERROR(left.status());
    TS_RETURN_IF_ERROR(right.status());
    return stats;
}

// Galloping search: cheap when the right side is much denser than the left.
std::vector<std::int64_t> asof_indices(std::span<const Timestamp> left,
                                       std::span<const Timestamp> right,
                                       const AsOfOptions& options) {
    std::vector<std::int64_t> out(left.size(), -1);
    std::size_t pos = 0;  // first right element not yet eligible
    for (std::size_t i = 0; i < left.size(); ++i) {
        const Timestamp t = left[i];
        std::size_t step = 1;
        std::size_t hi = pos;
        while (hi < right.size() && eligible(right[hi], t, options.allow_exact)) {
            pos = hi + 1;
            hi += step;
            step *= 2;
        }
        hi = std::min(hi, right.size());
        const auto first = right.begin() + static_cast<std::ptrdiff_t>(pos);
        const auto last = right.begin() + static_cast<std::ptrdiff_t>(hi);
        const auto it = options.allow_exact ? std::upper_bound(first, last, t)
                                            : std::lower_bound(first, last, t);
        pos = static_cast<std::size_t>(it - right.begin());
        if (pos > 0 && within(right[pos - 1], t, options.tolerance_ns)) {
            out[i] = static_cast<std::int64_t>(pos - 1);
        }
    }
    return out;
}

}  // namespace ts::query
