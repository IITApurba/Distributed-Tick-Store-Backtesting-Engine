#include <unistd.h>

#include <cerrno>
#include <cstring>

#include "tickstore/io/io_backend.hpp"

namespace ts::io {
namespace {

class PreadBackend final : public IoBackend {
public:
    Status read_batch(const File& file, std::span<ReadRequest> requests) override {
        for (auto& r : requests) {
            std::size_t done = 0;
            while (done < r.valid) {
                const ssize_t n = ::pread(file.fd(), r.dest + done, r.length - done,
                                          static_cast<off_t>(r.offset + done));
                if (n < 0) {
                    if (errno == EINTR) continue;
                    return Status::io("pread " + file.path() + ": " + std::strerror(errno));
                }
                if (n == 0) return Status::corruption("short read in " + file.path());
                done += static_cast<std::size_t>(n);
            }
        }
        return Status::ok();
    }
    const char* name() const override { return "pread"; }
};

}  // namespace

std::unique_ptr<IoBackend> make_pread_backend() { return std::make_unique<PreadBackend>(); }

std::unique_ptr<IoBackend> make_default_backend(unsigned queue_depth) {
    auto uring = make_uring_backend(queue_depth);
    if (uring.is_ok()) return std::move(uring).value();
    return make_pread_backend();
}

}  // namespace ts::io
