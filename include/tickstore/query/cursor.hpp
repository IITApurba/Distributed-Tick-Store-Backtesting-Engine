#pragma once
// Time-ordered stream of one symbol's events across all segments of a dataset.
#include <memory>
#include <string>
#include <vector>

#include "tickstore/codec/block_codec.hpp"
#include "tickstore/storage/catalog.hpp"

namespace ts::query {

struct ScanOptions {
    TimeRange range;
    unsigned columns = codec::kColAll;
    std::size_t prefetch_blocks = 16;
};

class SymbolCursor {
public:
    // `symbol_id` is stamped on every event returned.
    SymbolCursor(const storage::Catalog& catalog, const std::string& symbol, SymbolId symbol_id,
                 io::IoBackend& backend, ScanOptions options = {});

    // False at end of stream or on error; check status() afterwards.
    bool next(Event& out);
    // Discards `count` events, skipping whole blocks where the index allows it.
    Status skip(std::uint64_t count);
    const Status& status() const { return status_; }
    std::uint64_t consumed() const { return consumed_; }

private:
    // One segment's blocks, decoded `prefetch_blocks` at a time.
    struct Source {
        std::shared_ptr<storage::SegmentReader> reader;
        std::vector<std::size_t> blocks;
        std::size_t next_block = 0;
        std::vector<EventBatch> loaded;
        std::size_t batch = 0;
        std::size_t row = 0;
    };

    bool fill(Source& s);
    Source* earliest();
    void advance(Source& s);

    io::IoBackend& backend_;
    ScanOptions options_;
    SymbolId symbol_id_;
    std::vector<Source> sources_;
    Status status_;
    std::uint64_t consumed_ = 0;
};

}  // namespace ts::query
