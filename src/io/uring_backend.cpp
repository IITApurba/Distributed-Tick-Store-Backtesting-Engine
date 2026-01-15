// io_uring backend written against the raw kernel ABI, so liburing is not needed.
#include "tickstore/io/io_backend.hpp"

#if defined(__linux__) && __has_include(<linux/io_uring.h>)

#include <linux/io_uring.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <vector>

namespace ts::io {
namespace {

int uring_setup(unsigned entries, io_uring_params* params) {
    return static_cast<int>(::syscall(__NR_io_uring_setup, entries, params));
}
int uring_enter(int fd, unsigned to_submit, unsigned min_complete, unsigned flags) {
    return static_cast<int>(
        ::syscall(__NR_io_uring_enter, fd, to_submit, min_complete, flags, nullptr, 0));
}

unsigned load_acquire(unsigned* p) {
    return std::atomic_ref<unsigned>(*p).load(std::memory_order_acquire);
}
void store_release(unsigned* p, unsigned v) {
    std::atomic_ref<unsigned>(*p).store(v, std::memory_order_release);
}

struct Mapping {
    void* ptr = MAP_FAILED;
    std::size_t length = 0;
    ~Mapping() {
        if (ptr != MAP_FAILED) ::munmap(ptr, length);
    }
    bool map(int fd, std::size_t len, off_t offset) {
        length = len;
        ptr = ::mmap(nullptr, len, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_POPULATE, fd, offset);
        return ptr != MAP_FAILED;
    }
    template <typename T>
    T* at(unsigned offset) const {
        return reinterpret_cast<T*>(static_cast<std::uint8_t*>(ptr) + offset);
    }
};

class UringBackend final : public IoBackend {
public:
    ~UringBackend() override {
        if (ring_fd_ >= 0) ::close(ring_fd_);
    }

    Status init(unsigned depth) {
        io_uring_params p{};
        ring_fd_ = uring_setup(depth, &p);
        if (ring_fd_ < 0) return Status::unsupported("io_uring_setup failed");

        const std::size_t sq_len = p.sq_off.array + p.sq_entries * sizeof(unsigned);
        const std::size_t cq_len = p.cq_off.cqes + p.cq_entries * sizeof(io_uring_cqe);
        if (!sq_ring_.map(ring_fd_, sq_len, IORING_OFF_SQ_RING) ||
            !cq_ring_.map(ring_fd_, cq_len, IORING_OFF_CQ_RING) ||
            !sqes_map_.map(ring_fd_, p.sq_entries * sizeof(io_uring_sqe), IORING_OFF_SQES)) {
            return Status::io("io_uring mmap failed");
        }
        sq_tail_ = sq_ring_.at<unsigned>(p.sq_off.tail);
        sq_mask_ = *sq_ring_.at<unsigned>(p.sq_off.ring_mask);
        sq_array_ = sq_ring_.at<unsigned>(p.sq_off.array);
        cq_head_ = cq_ring_.at<unsigned>(p.cq_off.head);
        cq_tail_ = cq_ring_.at<unsigned>(p.cq_off.tail);
        cq_mask_ = *cq_ring_.at<unsigned>(p.cq_off.ring_mask);
        cqes_ = cq_ring_.at<io_uring_cqe>(p.cq_off.cqes);
        sqes_ = sqes_map_.at<io_uring_sqe>(0);
        depth_ = p.sq_entries;
        return Status::ok();
    }

    // Keeps up to depth_ reads in flight; short reads are resubmitted from where they stopped.
    Status read_batch(const File& file, std::span<ReadRequest> requests) override {
        std::vector<std::size_t> done(requests.size(), 0);
        std::vector<std::size_t> pending;
        for (std::size_t i = requests.size(); i > 0; --i) {
            if (requests[i - 1].valid > 0) pending.push_back(i - 1);
        }
        std::size_t in_flight = 0;
        unsigned unsubmitted = 0;
        Status failure;

        // After a failure we stop queueing but still drain, so buffers are not written later.
        while (in_flight > 0 || (failure.is_ok() && !pending.empty())) {
            while (failure.is_ok() && !pending.empty() && in_flight < depth_) {
                const std::size_t index = pending.back();
                pending.pop_back();
                // Direct reads must restart on an aligned boundary after a short read.
                if (file.direct()) done[index] = align_down(done[index], kDirectAlignment);
                push_sqe(file.fd(), requests[index], done[index], index);
                ++in_flight;
                ++unsubmitted;
            }
            const int rc = uring_enter(ring_fd_, unsubmitted, 1, IORING_ENTER_GETEVENTS);
            if (rc < 0) {
                if (errno == EINTR) continue;
                return Status::io(std::string("io_uring_enter: ") + std::strerror(errno));
            }
            unsubmitted -= static_cast<unsigned>(rc);

            unsigned head = *cq_head_;
            const unsigned tail = load_acquire(cq_tail_);
            for (; head != tail; ++head) {
                const io_uring_cqe& cqe = cqes_[head & cq_mask_];
                const auto index = static_cast<std::size_t>(cqe.user_data);
                --in_flight;
                if (cqe.res < 0) {
                    if (cqe.res == -EAGAIN || cqe.res == -EINTR) {
                        pending.push_back(index);
                    } else {
                        failure = Status::io("read " + file.path() + ": " +
                                             std::strerror(-cqe.res));
                    }
                } else if (cqe.res == 0) {
                    failure = Status::corruption("short read in " + file.path());
                } else {
                    done[index] += static_cast<std::size_t>(cqe.res);
                    if (done[index] < requests[index].valid) pending.push_back(index);
                }
            }
            store_release(cq_head_, head);
        }
        return failure;
    }

    const char* name() const override { return "io_uring"; }

private:
    void push_sqe(int fd, const ReadRequest& r, std::size_t done, std::size_t user_data) {
        const unsigned tail = *sq_tail_;
        const unsigned index = tail & sq_mask_;
        io_uring_sqe& sqe = sqes_[index];
        std::memset(&sqe, 0, sizeof(sqe));
        sqe.opcode = IORING_OP_READ;
        sqe.fd = fd;
        sqe.addr = reinterpret_cast<std::uint64_t>(r.dest + done);
        sqe.len = static_cast<unsigned>(r.length - done);
        sqe.off = r.offset + done;
        sqe.user_data = user_data;
        sq_array_[index] = index;
        store_release(sq_tail_, tail + 1);
    }

    int ring_fd_ = -1;
    unsigned depth_ = 0;
    Mapping sq_ring_, cq_ring_, sqes_map_;
    unsigned* sq_tail_ = nullptr;
    unsigned* sq_array_ = nullptr;
    unsigned* cq_head_ = nullptr;
    unsigned* cq_tail_ = nullptr;
    unsigned sq_mask_ = 0;
    unsigned cq_mask_ = 0;
    io_uring_cqe* cqes_ = nullptr;
    io_uring_sqe* sqes_ = nullptr;
};

}  // namespace

Result<std::unique_ptr<IoBackend>> make_uring_backend(unsigned queue_depth) {
    auto backend = std::make_unique<UringBackend>();
    TS_RETURN_IF_ERROR(backend->init(std::max(1u, queue_depth)));
    return std::unique_ptr<IoBackend>(std::move(backend));
}

}  // namespace ts::io

#else

namespace ts::io {
Result<std::unique_ptr<IoBackend>> make_uring_backend(unsigned) {
    return Status::unsupported("io_uring requires Linux");
}
}  // namespace ts::io

#endif
