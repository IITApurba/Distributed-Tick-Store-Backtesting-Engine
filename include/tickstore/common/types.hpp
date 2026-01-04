#pragma once
// Core market-data types. Prices are fixed-point integers so replay is bit-reproducible.
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace ts {

using Timestamp = std::int64_t;  // nanoseconds since the Unix epoch
using Price = std::int64_t;      // price * kPriceScale
using Quantity = std::uint32_t;
using SymbolId = std::uint32_t;

inline constexpr Price kPriceScale = 10'000;
inline constexpr Timestamp kMinTimestamp = std::numeric_limits<Timestamp>::min();
inline constexpr Timestamp kMaxTimestamp = std::numeric_limits<Timestamp>::max();

enum class EventType : std::uint8_t { kTrade = 0, kBid = 1, kAsk = 2 };
enum class Side : std::uint8_t { kNone = 0, kBuy = 1, kSell = 2 };

inline constexpr std::uint8_t make_flags(EventType type, Side side) {
    return static_cast<std::uint8_t>(static_cast<std::uint8_t>(type) |
                                     (static_cast<std::uint8_t>(side) << 2));
}
inline constexpr EventType type_of(std::uint8_t flags) {
    return static_cast<EventType>(flags & 0x3);
}
inline constexpr Side side_of(std::uint8_t flags) {
    return static_cast<Side>((flags >> 2) & 0x3);
}

struct Event {
    Timestamp ts = 0;
    Price price = 0;
    Quantity qty = 0;
    SymbolId symbol = 0;
    std::uint8_t flags = 0;

    EventType type() const { return type_of(flags); }
    Side side() const { return side_of(flags); }
    bool operator==(const Event&) const = default;
};

// Structure-of-arrays batch for a single symbol, ordered by timestamp.
struct EventBatch {
    SymbolId symbol = 0;
    std::vector<Timestamp> ts;
    std::vector<Price> price;
    std::vector<Quantity> qty;
    std::vector<std::uint8_t> flags;

    std::size_t size() const { return ts.size(); }
    bool empty() const { return ts.empty(); }

    void clear() {
        ts.clear();
        price.clear();
        qty.clear();
        flags.clear();
    }
    void reserve(std::size_t n) {
        ts.reserve(n);
        price.reserve(n);
        qty.reserve(n);
        flags.reserve(n);
    }
    void resize(std::size_t n) {
        ts.resize(n);
        price.resize(n);
        qty.resize(n);
        flags.resize(n);
    }
    void push_back(const Event& e) {
        ts.push_back(e.ts);
        price.push_back(e.price);
        qty.push_back(e.qty);
        flags.push_back(e.flags);
    }
    Event at(std::size_t i) const { return Event{ts[i], price[i], qty[i], symbol, flags[i]}; }
};

// Half-open time interval [begin, end).
struct TimeRange {
    Timestamp begin = kMinTimestamp;
    Timestamp end = kMaxTimestamp;

    bool contains(Timestamp t) const { return t >= begin && t < end; }
    bool overlaps(Timestamp lo, Timestamp hi) const { return lo < end && hi >= begin; }
};

}  // namespace ts
