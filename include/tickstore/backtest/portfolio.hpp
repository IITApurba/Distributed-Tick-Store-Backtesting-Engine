#pragma once
// Position and cash in integer fixed point, so results are exactly reproducible.
#include <cstdint>

#include "tickstore/backtest/order.hpp"

namespace ts::backtest {

struct Stats {
    std::int64_t cash = 0;  // fixed point, fees included
    std::int64_t position = 0;
    std::int64_t fees = 0;
    std::int64_t equity = 0;
    std::int64_t peak_equity = 0;
    std::int64_t max_drawdown = 0;
    std::uint64_t fills = 0;
    std::uint64_t volume = 0;
    std::uint64_t events = 0;
};

class Portfolio {
public:
    explicit Portfolio(std::int64_t fee_per_share = 0) : fee_per_share_(fee_per_share) {}

    void on_fill(const Fill& fill);
    void mark(Price price);
    void count_event() { ++stats_.events; }

    const Stats& stats() const { return stats_; }
    std::int64_t position() const { return stats_.position; }

    void save(ByteWriter& w) const;
    Status load(ByteReader& r);

private:
    std::int64_t fee_per_share_;
    Price mark_price_ = 0;
    Stats stats_;
};

void save_stats(const Stats& s, ByteWriter& w);
Status load_stats(ByteReader& r, Stats& s);

}  // namespace ts::backtest
