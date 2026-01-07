#pragma once
// Work-stealing thread pool: each thread owns a deque, pops LIFO and steals FIFO.
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace ts {

class ThreadPool {
public:
    using Job = std::function<void()>;

    explicit ThreadPool(std::size_t threads);
    ~ThreadPool();
    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    void submit(Job job);
    void wait_idle();
    std::size_t size() const { return threads_.size(); }
    std::uint64_t steals() const { return steals_.load(); }

private:
    struct Queue {
        std::mutex mutex;
        std::deque<Job> jobs;
    };

    void run(std::size_t index);
    bool try_pop(std::size_t index, Job& out);
    bool try_steal(std::size_t thief, Job& out);

    std::vector<std::unique_ptr<Queue>> queues_;
    std::vector<std::thread> threads_;
    std::mutex state_mutex_;
    std::condition_variable work_cv_;
    std::condition_variable idle_cv_;
    std::size_t queued_ = 0;  // guarded by state_mutex_
    std::size_t active_ = 0;  // guarded by state_mutex_
    bool stopping_ = false;   // guarded by state_mutex_
    std::atomic<std::size_t> next_{0};
    std::atomic<std::uint64_t> steals_{0};
};

}  // namespace ts
