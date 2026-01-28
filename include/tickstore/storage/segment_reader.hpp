#pragma once
// Read side of a segment: footer index plus batched, checksummed block reads.
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "tickstore/common/types.hpp"
#include "tickstore/io/io_backend.hpp"
#include "tickstore/storage/format.hpp"

namespace ts::storage {

struct ReaderOptions {
    bool direct_io = false;
    bool verify_checksums = true;
};

class SegmentReader {
public:
    static Result<std::shared_ptr<SegmentReader>> open(const std::string& path,
                                                       ReaderOptions options = {});

    const SegmentFooter& footer() const { return footer_; }
    const std::string& path() const { return file_.path(); }
    std::optional<std::uint32_t> local_symbol(const std::string& name) const;

    // Indices of the blocks holding `local_symbol` that intersect `range`.
    std::vector<std::size_t> select_blocks(std::uint32_t local_symbol, TimeRange range) const;

    // Reads and decodes the listed blocks with one batched submission.
    Status read_blocks(io::IoBackend& backend, const std::vector<std::size_t>& indices,
                       unsigned columns, std::vector<EventBatch>& out) const;

    // Recomputes the content hash and compares it with the footer.
    Status verify(io::IoBackend& backend) const;

private:
    SegmentReader(io::File file, SegmentFooter footer, ReaderOptions options);
    Status load_raw(io::IoBackend& backend, const std::vector<std::size_t>& indices,
                    io::AlignedBuffer& buffer, std::vector<ByteView>& views) const;

    io::File file_;
    SegmentFooter footer_;
    ReaderOptions options_;
};

}  // namespace ts::storage
