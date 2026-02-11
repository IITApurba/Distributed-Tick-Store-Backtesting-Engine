#pragma once
// Pulls tasks from a scheduler and runs them against a local or mounted dataset.
#include <atomic>
#include <chrono>
#include <string>

#include "tickstore/cluster/coordinator.hpp"

namespace ts::cluster {

struct WorkerConfig {
    std::string id;
    std::uint64_t checkpoint_every = 250'000;
    std::chrono::milliseconds idle_backoff{50};
    unsigned max_rpc_failures = 20;
};

struct WorkerStats {
    std::uint64_t tasks_completed = 0;
    std::uint64_t tasks_abandoned = 0;
};

class Worker {
public:
    Worker(const storage::Catalog& catalog, SchedulerClient& scheduler, WorkerConfig config);

    // Blocks until the job finishes, stop() is called or the scheduler is unreachable.
    Status run();
    void stop() { stopping_.store(true); }
    const WorkerStats& stats() const { return stats_; }

private:
    void execute(const JobSpec& job, const Assignment& assignment, io::IoBackend& backend);

    const storage::Catalog& catalog_;
    SchedulerClient& scheduler_;
    WorkerConfig config_;
    WorkerStats stats_;
    std::atomic<bool> stopping_{false};
};

}  // namespace ts::cluster
