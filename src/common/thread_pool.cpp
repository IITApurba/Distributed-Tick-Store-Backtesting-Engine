#include "tickstore/common/thread_pool.hpp"

#include <algorithm>

namespace ts {

ThreadPool::ThreadPool(std::size_t threads) {
    threads = std::max<std::size_t>(1, threads);
    for (std::size_t i = 0; i < threads; ++i) queues_.push_back(std::make_unique<Queue>());
    for (std::size_t i = 0; i < threads; ++i) threads_.emplace_back([this, i] { run(i); });
}

ThreadPool::~ThreadPool() {
    {
        std::lock_guard lock(state_mutex_);
        stopping_ = true;
    }
    work_cv_.notify_all();
    for (auto& t : threads_) t.join();
}

void ThreadPool::submit(Job job) {
    const std::size_t index = next_.fetch_add(1) % queues_.size();
    {
        // state_mutex_ is taken first so queued_ never lags behind the deques.
        std::lock_guard state(state_mutex_);
        std::lock_guard lock(queues_[index]->mutex);
        queues_[index]->jobs.push_back(std::move(job));
        ++queued_;
    }
    work_cv_.notify_one();
}

void ThreadPool::wait_idle() {
    std::unique_lock lock(state_mutex_);
    idle_cv_.wait(lock, [this] { return queued_ == 0 && active_ == 0; });
}

bool ThreadPool::try_pop(std::size_t index, Job& out) {
    std::lock_guard lock(queues_[index]->mutex);
    auto& jobs = queues_[index]->jobs;
    if (jobs.empty()) return false;
    out = std::move(jobs.back());
    jobs.pop_back();
    return true;
}

bool ThreadPool::try_steal(std::size_t thief, Job& out) {
    for (std::size_t k = 1; k < queues_.size(); ++k) {
        auto& victim = *queues_[(thief + k) % queues_.size()];
        std::lock_guard lock(victim.mutex);
        if (victim.jobs.empty()) continue;
        out = std::move(victim.jobs.front());
        victim.jobs.pop_front();
        steals_.fetch_add(1);
        return true;
    }
    return false;
}

void ThreadPool::run(std::size_t index) {
    while (true) {
        Job job;
        if (try_pop(index, job) || try_steal(index, job)) {
            {
                std::lock_guard lock(state_mutex_);
                --queued_;
                ++active_;
            }
            job();
            std::lock_guard lock(state_mutex_);
            --active_;
            if (queued_ == 0 && active_ == 0) idle_cv_.notify_all();
            continue;
        }
        std::unique_lock lock(state_mutex_);
        work_cv_.wait(lock, [this] { return stopping_ || queued_ > 0; });
        if (stopping_ && queued_ == 0) return;
    }
}

}  // namespace ts
