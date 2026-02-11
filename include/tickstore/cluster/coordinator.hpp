#pragma once
// Scheduler state machine: per-worker queues, work stealing, leases and fencing.
// Transport independent; the gRPC server and the in-process cluster both drive it.
#include <chrono>
#include <deque>
#include <map>
#include <mutex>
#include <optional>

#include "tickstore/backtest/report.hpp"
#include "tickstore/cluster/checkpoint_store.hpp"
#include "tickstore/cluster/task.hpp"

namespace ts::cluster {

using Clock = std::chrono::steady_clock;

struct CoordinatorConfig {
    std::chrono::milliseconds lease_timeout{15'000};
    unsigned max_attempts = 3;
    std::string checkpoint_dir;
};

enum class PollState { kAssigned, kWait, kFinished };

struct PollResult {
    PollState state = PollState::kWait;
    Assignment assignment;
};

struct Progress {
    std::size_t total = 0;
    std::size_t done = 0;
    std::size_t failed = 0;
    std::size_t running = 0;
    std::uint64_t steals = 0;
    std::uint64_t requeues = 0;
};

// What the worker needs; implemented locally and over gRPC.
class SchedulerClient {
public:
    virtual ~SchedulerClient() = default;
    virtual Result<JobSpec> register_worker(const std::string& worker) = 0;
    virtual Result<PollResult> request_work(const std::string& worker) = 0;
    // Also renews the lease. An error means the worker must drop the task.
    virtual Status report_checkpoint(const std::string& worker, std::uint64_t task_id,
                                     std::uint64_t epoch, const Bytes& checkpoint) = 0;
    virtual Status report_result(const std::string& worker, std::uint64_t task_id,
                                 std::uint64_t epoch, const backtest::Stats& stats) = 0;
    virtual Status report_failure(const std::string& worker, std::uint64_t task_id,
                                  std::uint64_t epoch, const std::string& error) = 0;
};

class Coordinator final : public SchedulerClient {
public:
    Coordinator(JobSpec job, std::vector<Task> tasks, CoordinatorConfig config);

    Result<JobSpec> register_worker(const std::string& worker) override;
    Result<PollResult> request_work(const std::string& worker) override;
    Status report_checkpoint(const std::string& worker, std::uint64_t task_id,
                             std::uint64_t epoch, const Bytes& checkpoint) override;
    Status report_result(const std::string& worker, std::uint64_t task_id, std::uint64_t epoch,
                         const backtest::Stats& stats) override;
    Status report_failure(const std::string& worker, std::uint64_t task_id, std::uint64_t epoch,
                          const std::string& error) override;

    // Returns tasks with expired leases to the backlog.
    void expire_leases(Clock::time_point now = Clock::now());

    bool finished() const;
    Progress progress() const;
    Result<backtest::Report> report() const;

private:
    enum class State { kPending, kRunning, kDone, kFailed };
    struct Slot {
        Task task;
        State state = State::kPending;
        std::string owner;
        std::uint64_t epoch = 0;
        unsigned attempts = 0;
        Clock::time_point deadline;
        Bytes checkpoint;
        backtest::Stats stats;
    };

    std::optional<std::size_t> take_task(const std::string& worker);
    Result<Slot*> owned_slot(const std::string& worker, std::uint64_t task_id,
                             std::uint64_t epoch);
    void requeue(std::size_t index, const std::string& reason);
    void expire_locked(Clock::time_point now);
    bool finished_locked() const;

    mutable std::mutex mutex_;
    JobSpec job_;
    CoordinatorConfig config_;
    CheckpointStore store_;
    std::vector<Slot> slots_;
    std::deque<std::size_t> backlog_;  // not yet owned by any worker, largest first
    std::map<std::string, std::deque<std::size_t>> queues_;
    std::uint64_t steals_ = 0;
    std::uint64_t requeues_ = 0;
};

}  // namespace ts::cluster
