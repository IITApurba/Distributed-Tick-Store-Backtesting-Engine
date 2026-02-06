#pragma once
// Pre-trade limits applied to every strategy order.
#include <cstdint>

#include "tickstore/common/types.hpp"

namespace ts::backtest {

struct RiskLimits {
    std::int64_t max_position = 10'000;
    Quantity max_order_qty = 1'000;
    std::size_t max_open_orders = 16;
    std::int64_t max_loss = 0;  // fixed point; 0 disables the kill switch
};

struct RiskContext {
    std::int64_t position = 0;
    std::uint64_t working_same_side = 0;
    std::size_t open_orders = 0;
    std::int64_t equity = 0;
};

// Returns the quantity allowed to be sent, possibly reduced, or zero to reject.
Quantity clamp_order(const RiskLimits& limits, const RiskContext& context, Side side,
                     Quantity qty);

}  // namespace ts::backtest
