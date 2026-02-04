#pragma once
// Orders, fills and the top-of-book view shared by the simulator and strategies.
#include <cstdint>

#include "tickstore/common/bytes.hpp"
#include "tickstore/common/types.hpp"

namespace ts::backtest {

using OrderId = std::uint64_t;

enum class OrderType : std::uint8_t { kMarket = 0, kLimit = 1 };

struct Order {
    OrderId id = 0;
    Side side = Side::kNone;
    OrderType type = OrderType::kMarket;
    Price limit = 0;
    Quantity qty = 0;
    Quantity filled = 0;
    Timestamp active_at = 0;  // when it reaches the simulated exchange
    Quantity queue_ahead = 0;
    bool resting = false;

    Quantity remaining() const { return qty - filled; }
};

struct Fill {
    OrderId order_id = 0;
    Timestamp ts = 0;
    Side side = Side::kNone;
    Price price = 0;
    Quantity qty = 0;
    bool maker = false;
};

struct Quote {
    Price bid = 0;
    Price ask = 0;
    Quantity bid_qty = 0;
    Quantity ask_qty = 0;

    bool two_sided() const { return bid > 0 && ask > 0; }
    Price mid() const { return (bid + ask) / 2; }

    void apply(const Event& e) {
        if (e.type() == EventType::kBid) {
            bid = e.price;
            bid_qty = e.qty;
        } else if (e.type() == EventType::kAsk) {
            ask = e.price;
            ask_qty = e.qty;
        }
    }
    void save(ByteWriter& w) const {
        w.put(bid);
        w.put(ask);
        w.put(bid_qty);
        w.put(ask_qty);
    }
    Status load(ByteReader& r) {
        TS_RETURN_IF_ERROR(r.get(bid));
        TS_RETURN_IF_ERROR(r.get(ask));
        TS_RETURN_IF_ERROR(r.get(bid_qty));
        return r.get(ask_qty);
    }
};

}  // namespace ts::backtest
