#pragma once
// A job is a backtest over many symbols; each symbol is one independent task.
#include <string>
#include <vector>

#include "tickstore/backtest/engine.hpp"

namespace ts::cluster {

struct JobSpec {
    backtest::BacktestConfig config;
    std::vector<std::string> symbols;  // empty means every symbol in the dataset
    std::string dataset_hash;          // workers refuse to run against other data
};

struct Task {
    std::uint64_t id = 0;
    std::string symbol;
    std::uint64_t estimated_rows = 0;
};

// Lease handed to a worker. `epoch` fences off reports from a superseded owner.
struct Assignment {
    Task task;
    std::uint64_t epoch = 0;
    Bytes checkpoint;
};

std::string config_hash(const backtest::BacktestConfig& config);
Bytes serialize_job(const JobSpec& job);
Status parse_job(ByteView data, JobSpec& out);
std::vector<Task> plan_tasks(const storage::Catalog& catalog, const JobSpec& job);

}  // namespace ts::cluster
