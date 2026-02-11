#include "tickstore/cluster/coordinator.hpp"

#include <algorithm>

#include "tickstore/common/hash.hpp"
#include "tickstore/common/logging.hpp"

namespace ts::cluster {
namespace {
std::string job_key(const JobSpec& job) {
    return to_hex(sha256(serialize_job(job))).substr(0, 24);
}
// A worker takes a small batch so that fast workers still find work to steal.
constexpr std::size_t kBatch = 4;
}  // namespace

Coordinator::Coordinator(JobSpec job, std::vector<Task> tasks, CoordinatorConfig config)
    : job_(std::move(job)), config_(std::move(config)),
      store_(config_.checkpoint_dir, job_key(job_)) {
    for (auto& t : tasks) {
        Slot slot;
        slot.task = std::move(t);
        slots_.push_back(std::move(slot));
    }
    auto saved = store_.load_all();
    if (saved.is_ok()) {
        for (auto& [id, task] : saved.value()) {
            if (id >= slots_.size()) continue;
            Slot& slot = slots_[id];
            if (task.done) {
                slot.state = State::kDone;
                slot.stats = task.stats;
            } else {
                slot.checkpoint = std::move(task.checkpoint);
            }
        }
    } else {
        TS_LOG(Warn) << "cannot recover checkpoints: " << saved.status().to_string();
    }
    std::vector<std::size_t> order;
    for (std::size_t i = 0; i < slots_.size(); ++i) {
        if (slots_[i].state == State::kPending) order.push_back(i);
    }
    std::stable_sort(order.begin(), order.end(), [this](std::size_t a, std::size_t b) {
        return slots_[a].task.estimated_rows > slots_[b].task.estimated_rows;
    });
    backlog_.assign(order.begin(), order.end());
}

Result<JobSpec> Coordinator::register_worker(const std::string& worker) {
    if (worker.empty()) return Status::invalid("worker id is empty");
    std::lock_guard lock(mutex_);
    queues_.try_emplace(worker);
    TS_LOG(Info) << "worker registered: " << worker;
    return job_;
}

// Own queue first, then the shared backlog, then steal from the most loaded worker.
std::optional<std::size_t> Coordinator::take_task(const std::string& worker) {
    auto& own = queues_[worker];
    if (own.empty()) {
        const std::size_t workers = std::max<std::size_t>(1, queues_.size());
        const std::size_t share = std::clamp<std::size_t>(backlog_.size() / workers, 1, kBatch);
        for (std::size_t i = 0; i < share && !backlog_.empty(); ++i) {
            own.push_back(backlog_.front());
            backlog_.pop_front();
        }
    }
    if (own.empty()) {
        std::deque<std::size_t>* victim = nullptr;
        for (auto& [name, queue] : queues_) {
            if (!queue.empty() && (victim == nullptr || queue.size() > victim->size())) {
                victim = &queue;
            }
        }
        if (victim == nullptr) return std::nullopt;
        own.push_back(victim->back());
        victim->pop_back();
        ++steals_;
    }
    const std::size_t index = own.front();
    own.pop_front();
    return index;
}

Result<PollResult> Coordinator::request_work(const std::string& worker) {
    std::lock_guard lock(mutex_);
    if (queues_.count(worker) == 0) return Status::precondition("worker is not registered");
    const auto now = Clock::now();
    expire_locked(now);

    PollResult result;
    if (finished_locked()) {
        result.state = PollState::kFinished;
        return result;
    }
    const auto index = take_task(worker);
    if (!index) return result;

    Slot& slot = slots_[*index];
    slot.state = State::kRunning;
    slot.owner = worker;
    ++slot.epoch;
    slot.deadline = now + config_.lease_timeout;
    result.state = PollState::kAssigned;
    result.assignment = Assignment{slot.task, slot.epoch, slot.checkpoint};
    return result;
}

Result<Coordinator::Slot*> Coordinator::owned_slot(const std::string& worker,
                                                   std::uint64_t task_id, std::uint64_t epoch) {
    if (task_id >= slots_.size()) return Status::not_found("unknown task");
    Slot& slot = slots_[task_id];
    if (slot.state != State::kRunning || slot.owner != worker || slot.epoch != epoch) {
        return Status::precondition("lease is no longer held");
    }
    return &slot;
}

Status Coordinator::report_checkpoint(const std::string& worker, std::uint64_t task_id,
                                      std::uint64_t epoch, const Bytes& checkpoint) {
    std::lock_guard lock(mutex_);
    TS_ASSIGN_OR_RETURN(Slot * slot, owned_slot(worker, task_id, epoch));
    slot->checkpoint = checkpoint;
    slot->deadline = Clock::now() + config_.lease_timeout;
    return store_.put_checkpoint(task_id, checkpoint);
}

Status Coordinator::report_result(const std::string& worker, std::uint64_t task_id,
                                  std::uint64_t epoch, const backtest::Stats& stats) {
    std::lock_guard lock(mutex_);
    TS_ASSIGN_OR_RETURN(Slot * slot, owned_slot(worker, task_id, epoch));
    TS_RETURN_IF_ERROR(store_.put_result(task_id, stats));
    slot->state = State::kDone;
    slot->stats = stats;
    slot->checkpoint.clear();
    return Status::ok();
}

Status Coordinator::report_failure(const std::string& worker, std::uint64_t task_id,
                                   std::uint64_t epoch, const std::string& error) {
    std::lock_guard lock(mutex_);
    TS_RETURN_IF_ERROR(owned_slot(worker, task_id, epoch).status());
    requeue(task_id, error);
    return Status::ok();
}

void Coordinator::requeue(std::size_t index, const std::string& reason) {
    Slot& slot = slots_[index];
    slot.owner.clear();
    if (++slot.attempts >= config_.max_attempts) {
        slot.state = State::kFailed;
        TS_LOG(Error) << "task " << slot.task.symbol << " failed permanently: " << reason;
        return;
    }
    slot.state = State::kPending;
    backlog_.push_front(index);
    ++requeues_;
    TS_LOG(Warn) << "requeue " << slot.task.symbol << ": " << reason;
}

void Coordinator::expire_locked(Clock::time_point now) {
    for (std::size_t i = 0; i < slots_.size(); ++i) {
        if (slots_[i].state == State::kRunning && slots_[i].deadline < now) {
            // Unstarted work queued on the dead worker goes back as well.
            auto& queue = queues_[slots_[i].owner];
            backlog_.insert(backlog_.end(), queue.begin(), queue.end());
            queue.clear();
            requeue(i, "lease expired on " + slots_[i].owner);
        }
    }
}

void Coordinator::expire_leases(Clock::time_point now) {
    std::lock_guard lock(mutex_);
    expire_locked(now);
}

bool Coordinator::finished_locked() const {
    return std::all_of(slots_.begin(), slots_.end(), [](const Slot& s) {
        return s.state == State::kDone || s.state == State::kFailed;
    });
}

bool Coordinator::finished() const {
    std::lock_guard lock(mutex_);
    return finished_locked();
}

Progress Coordinator::progress() const {
    std::lock_guard lock(mutex_);
    Progress p;
    p.total = slots_.size();
    for (const auto& s : slots_) {
        p.done += s.state == State::kDone;
        p.failed += s.state == State::kFailed;
        p.running += s.state == State::kRunning;
    }
    p.steals = steals_;
    p.requeues = requeues_;
    return p;
}

Result<backtest::Report> Coordinator::report() const {
    std::lock_guard lock(mutex_);
    std::vector<backtest::SymbolResult> results;
    for (const auto& s : slots_) {
        if (s.state == State::kFailed) return Status::unavailable("task failed: " + s.task.symbol);
        if (s.state != State::kDone) return Status::precondition("job is not finished");
        results.push_back({s.task.id, s.task.symbol, s.stats});
    }
    return backtest::make_report(job_.dataset_hash, config_hash(job_.config), std::move(results));
}

}  // namespace ts::cluster
