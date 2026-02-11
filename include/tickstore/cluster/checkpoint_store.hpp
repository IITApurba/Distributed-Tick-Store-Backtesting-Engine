#pragma once
// Durable task progress, so a restarted coordinator does not redo finished work.
#include <map>
#include <string>

#include "tickstore/backtest/portfolio.hpp"

namespace ts::cluster {

struct SavedTask {
    bool done = false;
    Bytes checkpoint;
    backtest::Stats stats;
};

class CheckpointStore {
public:
    // An empty directory disables persistence. `job_key` isolates different jobs.
    CheckpointStore(std::string directory, std::string job_key);

    Status put_checkpoint(std::uint64_t task_id, ByteView checkpoint);
    Status put_result(std::uint64_t task_id, const backtest::Stats& stats);
    Result<std::map<std::uint64_t, SavedTask>> load_all() const;
    bool enabled() const { return !directory_.empty(); }

private:
    Status write(std::uint64_t task_id, const SavedTask& task);

    std::string directory_;
};

}  // namespace ts::cluster
