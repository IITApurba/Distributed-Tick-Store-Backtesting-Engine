#include "tickstore/cluster/local_cluster.hpp"

#include <algorithm>
#include <mutex>

#include "tickstore/common/thread_pool.hpp"

namespace ts::cluster {

Result<LocalRunResult> run_local(const storage::Catalog& catalog, JobSpec job, std::size_t workers,
                                 CoordinatorConfig coordinator_config,
                                 std::uint64_t checkpoint_every) {
    workers = std::max<std::size_t>(1, workers);
    job.dataset_hash = catalog.dataset_hash();
    auto tasks = plan_tasks(catalog, job);
    if (tasks.empty()) return Status::invalid("job has no symbols");
    Coordinator coordinator(job, std::move(tasks), std::move(coordinator_config));

    std::mutex error_mutex;
    Status first_error;
    {
        ThreadPool pool(workers);
        for (std::size_t i = 0; i < workers; ++i) {
            pool.submit([&, i] {
                WorkerConfig config;
                config.id = "local-" + std::to_string(i);
                config.checkpoint_every = checkpoint_every;
                config.idle_backoff = std::chrono::milliseconds(2);
                Worker worker(catalog, coordinator, config);
                const Status status = worker.run();
                if (!status.is_ok()) {
                    std::lock_guard lock(error_mutex);
                    if (first_error.is_ok()) first_error = status;
                }
            });
        }
        pool.wait_idle();
    }
    TS_RETURN_IF_ERROR(first_error);
    TS_ASSIGN_OR_RETURN(auto report, coordinator.report());
    return LocalRunResult{std::move(report), coordinator.progress()};
}

}  // namespace ts::cluster
