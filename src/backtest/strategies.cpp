#include <algorithm>

#include "tickstore/backtest/strategy.hpp"

namespace ts::backtest {
namespace {

std::int64_t param(const Params& p, const std::string& key, std::int64_t fallback) {
    const auto it = p.find(key);
    return it == p.end() ? fallback : it->second;
}

// Integer exponential moving average with 8 fractional bits.
class Ema {
public:
    explicit Ema(std::int64_t span) : span_(std::max<std::int64_t>(1, span)) {}
    void add(std::int64_t x) {
        const std::int64_t scaled = x * 256;
        if (count_ == 0) value_ = scaled;
        else value_ += (scaled - value_) * 2 / (span_ + 1);
        ++count_;
    }
    std::int64_t value() const { return value_ / 256; }
    bool warm() const { return count_ >= static_cast<std::uint64_t>(span_); }
    void save(ByteWriter& w) const {
        w.put(value_);
        w.put(count_);
    }
    Status load(ByteReader& r) {
        TS_RETURN_IF_ERROR(r.get(value_));
        return r.get(count_);
    }

private:
    std::int64_t span_;
    std::int64_t value_ = 0;
    std::uint64_t count_ = 0;
};

// Moves the position toward `target` with a single market order at a time.
void trade_to(TradingContext& ctx, std::int64_t target) {
    if (ctx.open_orders() > 0) return;
    const std::int64_t diff = target - ctx.position();
    if (diff > 0) ctx.buy(static_cast<Quantity>(diff));
    else if (diff < 0) ctx.sell(static_cast<Quantity>(-diff));
}

// Long when the fast average is above the slow one, short when below.
class Momentum final : public Strategy {
public:
    explicit Momentum(const Params& p)
        : fast_(param(p, "fast", 50)), slow_(param(p, "slow", 500)), size_(param(p, "size", 100)),
          threshold_(param(p, "threshold", 50)) {}

    void on_event(const Event& e, TradingContext& ctx) override {
        if (e.type() != EventType::kTrade) return;
        fast_.add(e.price);
        slow_.add(e.price);
        if (!slow_.warm()) return;
        const std::int64_t signal = fast_.value() - slow_.value();
        if (signal > threshold_) trade_to(ctx, size_);
        else if (signal < -threshold_) trade_to(ctx, -size_);
    }
    void save(ByteWriter& w) const override {
        fast_.save(w);
        slow_.save(w);
    }
    Status load(ByteReader& r) override {
        TS_RETURN_IF_ERROR(fast_.load(r));
        return slow_.load(r);
    }

private:
    Ema fast_;
    Ema slow_;
    std::int64_t size_;
    std::int64_t threshold_;
};

// Fades moves away from a rolling mean and exits when price returns to it.
class MeanReversion final : public Strategy {
public:
    explicit MeanReversion(const Params& p)
        : mean_(param(p, "window", 200)), size_(param(p, "size", 100)),
          entry_(param(p, "entry", 200)) {}

    void on_event(const Event& e, TradingContext& ctx) override {
        if (e.type() != EventType::kTrade) return;
        mean_.add(e.price);
        if (!mean_.warm()) return;
        const std::int64_t deviation = e.price - mean_.value();
        if (deviation > entry_) trade_to(ctx, -size_);
        else if (deviation < -entry_) trade_to(ctx, size_);
        else if ((ctx.position() > 0 && deviation >= 0) ||
                 (ctx.position() < 0 && deviation <= 0)) {
            trade_to(ctx, 0);
        }
    }
    void save(ByteWriter& w) const override { mean_.save(w); }
    Status load(ByteReader& r) override { return mean_.load(r); }

private:
    Ema mean_;
    std::int64_t size_;
    std::int64_t entry_;
};

// Takes the side of the heavier top-of-book queue.
class Imbalance final : public Strategy {
public:
    explicit Imbalance(const Params& p)
        : size_(param(p, "size", 100)), ratio_pct_(param(p, "ratio_pct", 60)),
          hold_ns_(param(p, "hold_ns", 100'000'000)) {}

    void on_event(const Event& e, TradingContext& ctx) override {
        if (e.type() == EventType::kTrade || !ctx.quote().two_sided()) return;
        if (ctx.now() < next_decision_) return;
        const std::int64_t bid = ctx.quote().bid_qty;
        const std::int64_t ask = ctx.quote().ask_qty;
        if (bid + ask == 0) return;
        const std::int64_t imbalance = (bid - ask) * 100 / (bid + ask);
        std::int64_t target = 0;
        if (imbalance > ratio_pct_) target = size_;
        else if (imbalance < -ratio_pct_) target = -size_;
        if (target == ctx.position()) return;
        trade_to(ctx, target);
        next_decision_ = ctx.now() + hold_ns_;
    }
    void save(ByteWriter& w) const override { w.put(next_decision_); }
    Status load(ByteReader& r) override { return r.get(next_decision_); }

private:
    std::int64_t size_;
    std::int64_t ratio_pct_;
    Timestamp hold_ns_;
    Timestamp next_decision_ = 0;
};

// Quotes both sides, shifting quotes against inventory.
class MarketMaker final : public Strategy {
public:
    explicit MarketMaker(const Params& p)
        : size_(param(p, "size", 100)), edge_(param(p, "edge", 100)),
          skew_(param(p, "skew", 1)), max_inventory_(param(p, "max_inventory", 1000)) {}

    void on_event(const Event& e, TradingContext& ctx) override {
        if (e.type() == EventType::kTrade || !ctx.quote().two_sided()) return;
        const Price mid = ctx.quote().mid();
        if (mid == last_mid_ && ctx.open_orders() > 0) return;
        last_mid_ = mid;
        ctx.cancel_all();
        const Price reservation = mid - skew_ * ctx.position() / std::max<std::int64_t>(1, size_);
        const auto qty = static_cast<Quantity>(size_);
        if (ctx.position() < max_inventory_) ctx.limit(Side::kBuy, reservation - edge_, qty);
        if (ctx.position() > -max_inventory_) ctx.limit(Side::kSell, reservation + edge_, qty);
    }
    void save(ByteWriter& w) const override { w.put(last_mid_); }
    Status load(ByteReader& r) override { return r.get(last_mid_); }

private:
    std::int64_t size_;
    Price edge_;
    Price skew_;
    std::int64_t max_inventory_;
    Price last_mid_ = 0;
};

}  // namespace

std::vector<std::string> strategy_names() { return {"momentum", "meanrev", "imbalance", "maker"}; }

Result<std::unique_ptr<Strategy>> make_strategy(const std::string& name, const Params& params) {
    std::unique_ptr<Strategy> out;
    if (name == "momentum") out = std::make_unique<Momentum>(params);
    else if (name == "meanrev") out = std::make_unique<MeanReversion>(params);
    else if (name == "imbalance") out = std::make_unique<Imbalance>(params);
    else if (name == "maker") out = std::make_unique<MarketMaker>(params);
    else return Status::not_found("unknown strategy: " + name);
    return out;
}

}  // namespace ts::backtest
