#pragma once
// Simulated exchange: order latency, marketable fills and queue-position estimate.
#include <vector>

#include "tickstore/backtest/order.hpp"

namespace ts::backtest {

struct ExecutionConfig {
    Timestamp latency_ns = 50'000;
    bool queue_model = true;  // false: a resting order fills on any touch
};

class ExecutionSimulator {
public:
    explicit ExecutionSimulator(ExecutionConfig config = {}) : config_(config) {}

    OrderId submit(Timestamp now, Side side, OrderType type, Price limit, Quantity qty);
    void cancel(OrderId id);
    void cancel_all();

    // Advances the simulation by one market event and appends resulting fills.
    void on_event(const Event& e, const Quote& quote, std::vector<Fill>& fills);

    std::size_t open_orders() const { return orders_.size(); }
    // Signed quantity still working on one side, used by risk checks.
    std::uint64_t working_qty(Side side) const;

    void save(ByteWriter& w) const;
    Status load(ByteReader& r);

private:
    void activate(Order& o, const Quote& quote, Timestamp now, std::vector<Fill>& fills);
    void match_resting(Order& o, const Event& e, std::vector<Fill>& fills);
    static void fill(Order& o, Timestamp ts, Price price, Quantity qty, bool maker,
                     std::vector<Fill>& fills);

    ExecutionConfig config_;
    std::vector<Order> orders_;  // submission order, which fixes fill priority
    OrderId next_id_ = 1;
};

}  // namespace ts::backtest
