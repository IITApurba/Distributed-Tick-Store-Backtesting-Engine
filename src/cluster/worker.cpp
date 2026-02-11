#include "tickstore/cluster/worker.hpp"

#include <thread>

#include "tickstore/common/logging.hpp"

namespace ts::cluster {

Worker::Worker(const storage::Catalog& catalog, SchedulerClient& scheduler, WorkerConfig config)
    : catalog_(catalog), scheduler_(scheduler), config_(std::move(config)) {}

Status Worker::run() {
    TS_ASSIGN_OR_RETURN(const JobSpec job, scheduler_.register_worker(config_.id));
    if (job.dataset_hash != catalog_.dataset_hash()) {
        return Status::precondition("local dataset differs from the job's dataset");
    }
    auto backend = io::make_default_backend();
    unsigned failures = 0;
    while (!stopping_.load()) {
        auto poll = scheduler_.request_work(config_.id);
        if (!poll.is_ok()) {
            if (++failures >= config_.max_rpc_failures) return poll.status();
            std::this_thread::sleep_for(config_.idle_backoff * failures);
            // The coordinator may have restarted and forgotten us.
            static_cast<void>(scheduler_.register_worker(config_.id));
            continue;
        }
        failures = 0;
        switch (poll.value().state) {
            case PollState::kFinished:
                return Status::ok();
            case PollState::kWait:
                std::this_thread::sleep_for(config_.idle_backoff);
                break;
            case PollState::kAssigned:
                execute(job, poll.value().assignment, *backend);
                break;
        }
    }
    return Status::ok();
}

void Worker::execute(const JobSpec& job, const Assignment& a, io::IoBackend& backend) {
    backtest::RunHooks hooks;
    hooks.checkpoint_every = config_.checkpoint_every;
    hooks.on_checkpoint = [&](const Bytes& checkpoint, std::uint64_t) {
        if (stopping_.load()) return false;
        return scheduler_.report_checkpoint(config_.id, a.task.id, a.epoch, checkpoint).is_ok();
    };
    auto outcome = backtest::run_backtest(catalog_, a.task.symbol, job.config, backend,
                                          a.checkpoint, hooks);
    Status sent;
    if (!outcome.is_ok()) {
        sent = scheduler_.report_failure(config_.id, a.task.id, a.epoch,
                                         outcome.status().to_string());
        ++stats_.tasks_abandoned;
    } else if (outcome.value().completed) {
        sent = scheduler_.report_result(config_.id, a.task.id, a.epoch, outcome.value().stats);
        if (sent.is_ok()) ++stats_.tasks_completed;
        else ++stats_.tasks_abandoned;
    } else {
        ++stats_.tasks_abandoned;
    }
    if (!sent.is_ok()) TS_LOG(Warn) << "report for " << a.task.symbol << ": " << sent.to_string();
}

}  // namespace ts::cluster
