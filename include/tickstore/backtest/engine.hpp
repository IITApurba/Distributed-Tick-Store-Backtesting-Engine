#pragma once
// Event-driven backtest of one strategy instance on one symbol.
#include <functional>
#include <memory>

#include "tickstore/backtest/execution.hpp"
#include "tickstore/backtest/portfolio.hpp"
#include "tickstore/backtest/risk.hpp"
#include "tickstore/backtest/strategy.hpp"
#include "tickstore/query/cursor.hpp"

namespace ts::backtest {

struct BacktestConfig {
    std::string strategy = "momentum";
    Params params;
    TimeRange range;
    ExecutionConfig execution;
    RiskLimits risk;
    std::int64_t fee_per_share = 1;
};

class BacktestEngine final : private TradingContext {
public:
    static Result<std::unique_ptr<BacktestEngine>> create(const BacktestConfig& config);

    void process(const Event& e);
    const Stats& stats() const { return portfolio_.stats(); }
    std::uint64_t events_processed() const { return portfolio_.stats().events; }

    // Everything needed to continue: stream offset, book, orders, portfolio, strategy.
    Bytes checkpoint() const;
    Status restore(ByteView data);

private:
    BacktestEngine(const BacktestConfig& config, std::unique_ptr<Strategy> strategy);

    Timestamp now() const override { return now_; }
    const Quote& quote() const override { return quote_; }
    std::int64_t position() const override { return portfolio_.position(); }
    std::size_t open_orders() const override { return exchange_.open_orders(); }
    OrderId buy(Quantity qty) override { return send(Side::kBuy, OrderType::kMarket, 0, qty); }
    OrderId sell(Quantity qty) override { return send(Side::kSell, OrderType::kMarket, 0, qty); }
    OrderId limit(Side side, Price price, Quantity qty) override {
        return send(side, OrderType::kLimit, price, qty);
    }
    void cancel(OrderId id) override { exchange_.cancel(id); }
    void cancel_all() override { exchange_.cancel_all(); }

    OrderId send(Side side, OrderType type, Price price, Quantity qty);

    BacktestConfig config_;
    std::unique_ptr<Strategy> strategy_;
    ExecutionSimulator exchange_;
    Portfolio portfolio_;
    Quote quote_;
    Timestamp now_ = 0;
    std::vector<Fill> fills_;
};

struct RunHooks {
    std::uint64_t checkpoint_every = 0;  // events; 0 disables
    // Return false to abandon the run (lease lost or shutting down).
    std::function<bool(const Bytes& checkpoint, std::uint64_t events)> on_checkpoint;
};

struct RunOutcome {
    Stats stats;
    bool completed = false;
};

Result<RunOutcome> run_backtest(const storage::Catalog& catalog, const std::string& symbol,
                                const BacktestConfig& config, io::IoBackend& backend,
                                ByteView resume_from = {}, const RunHooks& hooks = {});

}  // namespace ts::backtest
