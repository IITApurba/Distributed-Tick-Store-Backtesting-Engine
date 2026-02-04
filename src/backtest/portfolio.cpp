#include "tickstore/backtest/portfolio.hpp"

#include <algorithm>

namespace ts::backtest {

void Portfolio::on_fill(const Fill& fill) {
    const auto qty = static_cast<std::int64_t>(fill.qty);
    const std::int64_t signed_qty = fill.side == Side::kBuy ? qty : -qty;
    const std::int64_t fee = fee_per_share_ * qty;
    stats_.position += signed_qty;
    stats_.cash -= signed_qty * fill.price + fee;
    stats_.fees += fee;
    stats_.volume += fill.qty;
    ++stats_.fills;
    mark(mark_price_ != 0 ? mark_price_ : fill.price);
}

void Portfolio::mark(Price price) {
    mark_price_ = price;
    stats_.equity = stats_.cash + stats_.position * price;
    stats_.peak_equity = std::max(stats_.peak_equity, stats_.equity);
    stats_.max_drawdown = std::max(stats_.max_drawdown, stats_.peak_equity - stats_.equity);
}

void save_stats(const Stats& s, ByteWriter& w) {
    w.put(s.cash);
    w.put(s.position);
    w.put(s.fees);
    w.put(s.equity);
    w.put(s.peak_equity);
    w.put(s.max_drawdown);
    w.put(s.fills);
    w.put(s.volume);
    w.put(s.events);
}

Status load_stats(ByteReader& r, Stats& s) {
    TS_RETURN_IF_ERROR(r.get(s.cash));
    TS_RETURN_IF_ERROR(r.get(s.position));
    TS_RETURN_IF_ERROR(r.get(s.fees));
    TS_RETURN_IF_ERROR(r.get(s.equity));
    TS_RETURN_IF_ERROR(r.get(s.peak_equity));
    TS_RETURN_IF_ERROR(r.get(s.max_drawdown));
    TS_RETURN_IF_ERROR(r.get(s.fills));
    TS_RETURN_IF_ERROR(r.get(s.volume));
    return r.get(s.events);
}

void Portfolio::save(ByteWriter& w) const {
    w.put(mark_price_);
    save_stats(stats_, w);
}

Status Portfolio::load(ByteReader& r) {
    TS_RETURN_IF_ERROR(r.get(mark_price_));
    return load_stats(r, stats_);
}

}  // namespace ts::backtest
