#include "tickstore/backtest/execution.hpp"

#include <algorithm>

namespace ts::backtest {

OrderId ExecutionSimulator::submit(Timestamp now, Side side, OrderType type, Price limit,
                                   Quantity qty) {
    if (qty == 0 || side == Side::kNone) return 0;
    Order o;
    o.id = next_id_++;
    o.side = side;
    o.type = type;
    o.limit = limit;
    o.qty = qty;
    o.active_at = now + config_.latency_ns;
    orders_.push_back(o);
    return o.id;
}

void ExecutionSimulator::cancel(OrderId id) {
    std::erase_if(orders_, [id](const Order& o) { return o.id == id; });
}

void ExecutionSimulator::cancel_all() { orders_.clear(); }

std::uint64_t ExecutionSimulator::working_qty(Side side) const {
    std::uint64_t total = 0;
    for (const auto& o : orders_) {
        if (o.side == side) total += o.remaining();
    }
    return total;
}

void ExecutionSimulator::fill(Order& o, Timestamp ts, Price price, Quantity qty, bool maker,
                              std::vector<Fill>& fills) {
    qty = std::min(qty, o.remaining());
    if (qty == 0) return;
    o.filled += qty;
    fills.push_back(Fill{o.id, ts, o.side, price, qty, maker});
}

// First event at or after arrival: cross the spread if marketable, otherwise join the queue.
void ExecutionSimulator::activate(Order& o, const Quote& q, Timestamp now,
                                  std::vector<Fill>& fills) {
    const bool buy = o.side == Side::kBuy;
    const Price opposite = buy ? q.ask : q.bid;
    const Quantity available = buy ? q.ask_qty : q.bid_qty;
    if (opposite <= 0) return;  // wait for a quote

    const bool marketable = o.type == OrderType::kMarket ||
                            (buy ? o.limit >= opposite : o.limit <= opposite);
    if (marketable) {
        // A market order takes displayed size and keeps the remainder working.
        fill(o, now, opposite, available, false, fills);
        if (o.type == OrderType::kLimit) o.resting = true;
        return;
    }
    o.resting = true;
    const Price same = buy ? q.bid : q.ask;
    if (o.limit == same) o.queue_ahead = buy ? q.bid_qty : q.ask_qty;
}

void ExecutionSimulator::match_resting(Order& o, const Event& e, std::vector<Fill>& fills) {
    if (e.type() != EventType::kTrade) return;
    const bool buy = o.side == Side::kBuy;
    const bool through = buy ? e.price < o.limit : e.price > o.limit;
    if (through) {
        fill(o, e.ts, o.limit, o.remaining(), true, fills);
        return;
    }
    // At our price, only an aggressor from the other side consumes our queue.
    if (e.price != o.limit || e.side() == o.side) return;
    if (!config_.queue_model) {
        fill(o, e.ts, o.limit, e.qty, true, fills);
        return;
    }
    const Quantity consumed = std::min(o.queue_ahead, e.qty);
    o.queue_ahead -= consumed;
    fill(o, e.ts, o.limit, e.qty - consumed, true, fills);
}

void ExecutionSimulator::on_event(const Event& e, const Quote& quote, std::vector<Fill>& fills) {
    for (auto& o : orders_) {
        if (e.ts < o.active_at) continue;
        if (o.resting) {
            match_resting(o, e, fills);
        } else {
            activate(o, quote, e.ts, fills);
        }
    }
    std::erase_if(orders_, [](const Order& o) { return o.remaining() == 0; });
}

void ExecutionSimulator::save(ByteWriter& w) const {
    w.put(next_id_);
    w.put<std::uint32_t>(static_cast<std::uint32_t>(orders_.size()));
    for (const auto& o : orders_) {
        w.put(o.id);
        w.put(o.side);
        w.put(o.type);
        w.put(o.limit);
        w.put(o.qty);
        w.put(o.filled);
        w.put(o.active_at);
        w.put(o.queue_ahead);
        w.put<std::uint8_t>(o.resting ? 1 : 0);
    }
}

Status ExecutionSimulator::load(ByteReader& r) {
    std::uint32_t count = 0;
    TS_RETURN_IF_ERROR(r.get(next_id_));
    TS_RETURN_IF_ERROR(r.get(count));
    orders_.clear();
    for (std::uint32_t i = 0; i < count; ++i) {
        Order o;
        std::uint8_t resting = 0;
        TS_RETURN_IF_ERROR(r.get(o.id));
        TS_RETURN_IF_ERROR(r.get(o.side));
        TS_RETURN_IF_ERROR(r.get(o.type));
        TS_RETURN_IF_ERROR(r.get(o.limit));
        TS_RETURN_IF_ERROR(r.get(o.qty));
        TS_RETURN_IF_ERROR(r.get(o.filled));
        TS_RETURN_IF_ERROR(r.get(o.active_at));
        TS_RETURN_IF_ERROR(r.get(o.queue_ahead));
        TS_RETURN_IF_ERROR(r.get(resting));
        o.resting = resting != 0;
        orders_.push_back(o);
    }
    return Status::ok();
}

}  // namespace ts::backtest
