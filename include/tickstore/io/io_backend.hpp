#pragma once
// Batched positional reads. Implementations: pread (portable) and io_uring (Linux).
#include <memory>
#include <span>

#include "tickstore/io/aligned_buffer.hpp"
#include "tickstore/io/file.hpp"

namespace ts::io {

struct ReadRequest {
    std::uint64_t offset = 0;
    std::size_t length = 0;
    std::uint8_t* dest = nullptr;
    std::size_t valid = 0;  // bytes that must be read; the rest may be past EOF
};

class IoBackend {
public:
    virtual ~IoBackend() = default;
    // Completes every request or returns the first failure.
    virtual Status read_batch(const File& file, std::span<ReadRequest> requests) = 0;
    virtual const char* name() const = 0;
};

std::unique_ptr<IoBackend> make_pread_backend();
// Returns an error when the kernel or platform has no io_uring.
Result<std::unique_ptr<IoBackend>> make_uring_backend(unsigned queue_depth);
// io_uring when available, pread otherwise.
std::unique_ptr<IoBackend> make_default_backend(unsigned queue_depth = 64);

}  // namespace ts::io
