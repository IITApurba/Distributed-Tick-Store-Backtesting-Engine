#pragma once
// Combines per-symbol results into a deterministic, hashable report.
#include <string>
#include <vector>

#include "tickstore/backtest/portfolio.hpp"

namespace ts::backtest {

struct SymbolResult {
    std::uint64_t task_id = 0;
    std::string symbol;
    Stats stats;
};

struct Report {
    std::string dataset_hash;
    std::string config_hash;
    std::vector<SymbolResult> results;  // sorted by task id
    std::int64_t total_pnl = 0;
    std::int64_t total_fees = 0;
    std::uint64_t total_events = 0;
    std::uint64_t total_fills = 0;
    std::string result_hash;  // equal for equal inputs, however work was scheduled
};

Report make_report(std::string dataset_hash, std::string config_hash,
                   std::vector<SymbolResult> results);
std::string to_text(const Report& report);
std::string to_json(const Report& report);

}  // namespace ts::backtest
