#include "tickstore/backtest/engine.hpp"

namespace ts::backtest {
namespace {
constexpr std::uint32_t kCheckpointVersion = 1;
}

BacktestEngine::BacktestEngine(const BacktestConfig& config, std::unique_ptr<Strategy> strategy)
    : config_(config), strategy_(std::move(strategy)), exchange_(config.execution),
      portfolio_(config.fee_per_share) {}

Result<std::unique_ptr<BacktestEngine>> BacktestEngine::create(const BacktestConfig& config) {
    TS_ASSIGN_OR_RETURN(auto strategy, make_strategy(config.strategy, config.params));
    return std::unique_ptr<BacktestEngine>(new BacktestEngine(config, std::move(strategy)));
}

OrderId BacktestEngine::send(Side side, OrderType type, Price price, Quantity qty) {
    RiskContext context;
    context.position = portfolio_.position();
    context.working_same_side = exchange_.working_qty(side);
    context.open_orders = exchange_.open_orders();
    context.equity = portfolio_.stats().equity;
    const Quantity allowed = clamp_order(config_.risk, context, side, qty);
    if (allowed == 0) return 0;
    return exchange_.submit(now_, side, type, price, allowed);
}

// Order matters for causality: book update, then fills of earlier orders, then the strategy.
void BacktestEngine::process(const Event& e) {
    now_ = e.ts;
    quote_.apply(e);
    fills_.clear();
    exchange_.on_event(e, quote_, fills_);
    portfolio_.count_event();
    for (const auto& f : fills_) {
        portfolio_.on_fill(f);
        strategy_->on_fill(f, *this);
    }
    if (quote_.two_sided()) portfolio_.mark(quote_.mid());
    strategy_->on_event(e, *this);
}

Bytes BacktestEngine::checkpoint() const {
    ByteWriter w;
    w.put(kCheckpointVersion);
    w.put<std::uint64_t>(events_processed());
    w.put(now_);
    quote_.save(w);
    exchange_.save(w);
    portfolio_.save(w);
    strategy_->save(w);
    return w.take();
}

Status BacktestEngine::restore(ByteView data) {
    ByteReader r(data);
    std::uint32_t version = 0;
    std::uint64_t events = 0;
    TS_RETURN_IF_ERROR(r.get(version));
    if (version != kCheckpointVersion) return Status::unsupported("checkpoint version");
    TS_RETURN_IF_ERROR(r.get(events));
    TS_RETURN_IF_ERROR(r.get(now_));
    TS_RETURN_IF_ERROR(quote_.load(r));
    TS_RETURN_IF_ERROR(exchange_.load(r));
    TS_RETURN_IF_ERROR(portfolio_.load(r));
    TS_RETURN_IF_ERROR(strategy_->load(r));
    if (r.remaining() != 0 || events != events_processed()) {
        return Status::corruption("checkpoint is inconsistent");
    }
    return Status::ok();
}

Result<RunOutcome> run_backtest(const storage::Catalog& catalog, const std::string& symbol,
                                const BacktestConfig& config, io::IoBackend& backend,
                                ByteView resume_from, const RunHooks& hooks) {
    TS_ASSIGN_OR_RETURN(auto engine, BacktestEngine::create(config));
    query::ScanOptions scan;
    scan.range = config.range;
    query::SymbolCursor cursor(catalog, symbol, 0, backend, scan);

    if (!resume_from.empty()) {
        TS_RETURN_IF_ERROR(engine->restore(resume_from));
        TS_RETURN_IF_ERROR(cursor.skip(engine->events_processed()));
    }

    Event e;
    while (cursor.next(e)) {
        engine->process(e);
        if (hooks.checkpoint_every != 0 && hooks.on_checkpoint &&
            engine->events_processed() % hooks.checkpoint_every == 0) {
            if (!hooks.on_checkpoint(engine->checkpoint(), engine->events_processed())) {
                return RunOutcome{engine->stats(), false};
            }
        }
    }
    TS_RETURN_IF_ERROR(cursor.status());
    return RunOutcome{engine->stats(), true};
}

}  // namespace ts::backtest
