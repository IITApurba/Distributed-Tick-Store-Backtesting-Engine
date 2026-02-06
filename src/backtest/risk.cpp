#include "tickstore/backtest/risk.hpp"

#include <algorithm>

namespace ts::backtest {

Quantity clamp_order(const RiskLimits& limits, const RiskContext& context, Side side,
                     Quantity qty) {
    if (side == Side::kNone || context.open_orders >= limits.max_open_orders) return 0;

    const std::int64_t direction = side == Side::kBuy ? 1 : -1;
    // Exposure if everything already working on this side were to fill.
    const std::int64_t exposure = direction * context.position +
                                  static_cast<std::int64_t>(context.working_same_side);
    // After a loss breach only position-reducing orders are accepted.
    std::int64_t room = limits.max_position - exposure;
    if (limits.max_loss > 0 && context.equity <= -limits.max_loss) {
        room = -exposure;
    }
    if (room <= 0) return 0;
    const Quantity capped = std::min(qty, limits.max_order_qty);
    return static_cast<Quantity>(std::min<std::int64_t>(capped, room));
}

}  // namespace ts::backtest
