#pragma once
// Strategy interface. State must round-trip through save/load for checkpointing.
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "tickstore/backtest/order.hpp"

namespace ts::backtest {

using Params = std::map<std::string, std::int64_t>;

class TradingContext {
public:
    virtual ~TradingContext() = default;
    virtual Timestamp now() const = 0;
    virtual const Quote& quote() const = 0;
    virtual std::int64_t position() const = 0;
    virtual std::size_t open_orders() const = 0;
    virtual OrderId buy(Quantity qty) = 0;
    virtual OrderId sell(Quantity qty) = 0;
    virtual OrderId limit(Side side, Price price, Quantity qty) = 0;
    virtual void cancel(OrderId id) = 0;
    virtual void cancel_all() = 0;
};

class Strategy {
public:
    virtual ~Strategy() = default;
    virtual void on_event(const Event& e, TradingContext& context) = 0;
    virtual void on_fill(const Fill&, TradingContext&) {}
    virtual void save(ByteWriter& w) const = 0;
    virtual Status load(ByteReader& r) = 0;
};

// Built-ins: "momentum", "meanrev", "imbalance", "maker".
Result<std::unique_ptr<Strategy>> make_strategy(const std::string& name, const Params& params);
std::vector<std::string> strategy_names();

}  // namespace ts::backtest
