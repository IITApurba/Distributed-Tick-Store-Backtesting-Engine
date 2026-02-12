#pragma once
// Runs the coordinator and N workers as threads of one process.
#include "tickstore/cluster/coordinator.hpp"
#include "tickstore/cluster/worker.hpp"

namespace ts::cluster {

struct LocalRunResult {
    backtest::Report report;
    Progress progress;
};

Result<LocalRunResult> run_local(const storage::Catalog& catalog, JobSpec job, std::size_t workers,
                                 CoordinatorConfig coordinator_config = {},
                                 std::uint64_t checkpoint_every = 250'000);

}  // namespace ts::cluster
