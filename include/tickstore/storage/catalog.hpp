#pragma once
// A dataset is a directory of immutable segments listed in a MANIFEST.
#include <memory>
#include <string>
#include <vector>

#include "tickstore/common/types.hpp"
#include "tickstore/storage/segment_reader.hpp"
#include "tickstore/storage/segment_writer.hpp"

namespace ts::storage {

struct SegmentEntry {
    std::string file;  // relative to the dataset root, named after its content hash
    std::string hash;
    std::uint64_t rows = 0;
};

class Catalog {
public:
    // Loads the manifest, or starts an empty dataset when there is none.
    static Result<Catalog> open(const std::string& root, ReaderOptions options = {});

    // Writes the writer's contents as a new segment and records it in the manifest.
    Status commit(SegmentWriter& writer);
    // Atomically swaps a set of segments for another (used by compaction).
    Status replace(const std::vector<std::string>& remove_files, SegmentWriter& writer);

    const std::string& root() const { return root_; }
    const std::vector<SegmentEntry>& entries() const { return entries_; }
    const std::vector<std::shared_ptr<SegmentReader>>& segments() const { return readers_; }

    std::vector<std::string> symbols() const;
    std::uint64_t total_rows() const;
    // Stable identifier of the exact data contents, recorded with every backtest.
    std::string dataset_hash() const;

private:
    Result<SegmentEntry> write_segment(SegmentWriter& writer);
    Status save_manifest(const std::vector<SegmentEntry>& entries) const;
    Status load_readers();

    std::string root_;
    ReaderOptions options_;
    std::vector<SegmentEntry> entries_;
    std::vector<std::shared_ptr<SegmentReader>> readers_;
};

}  // namespace ts::storage
