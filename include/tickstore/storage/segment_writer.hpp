#pragma once
// Buffers events per symbol and writes them as an immutable segment.
#include <map>
#include <string>

#include "tickstore/common/types.hpp"
#include "tickstore/storage/format.hpp"

namespace ts::storage {

struct WriterOptions {
    std::size_t block_rows = 4096;
};

class SegmentWriter {
public:
    explicit SegmentWriter(WriterOptions options = {});

    // Events of one symbol must arrive in non-decreasing timestamp order.
    Status append(const std::string& symbol, const Event& event);
    std::uint64_t rows() const { return rows_; }

    // Writes the file atomically and returns its footer.
    Result<SegmentFooter> finish(const std::string& path);

private:
    WriterOptions options_;
    std::map<std::string, EventBatch> pending_;  // ordered, so output is deterministic
    std::uint64_t rows_ = 0;
};

}  // namespace ts::storage
