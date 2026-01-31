#pragma once
// Merges runs of small segments so queries touch fewer files and blocks.
#include "tickstore/storage/catalog.hpp"

namespace ts::storage {

struct CompactionOptions {
    std::uint64_t small_segment_rows = 1'000'000;
    std::uint64_t target_rows = 4'000'000;
    WriterOptions writer;
};

struct CompactionStats {
    std::size_t merged_segments = 0;
    std::size_t new_segments = 0;
};

Result<CompactionStats> compact(Catalog& catalog, CompactionOptions options = {});

}  // namespace ts::storage
