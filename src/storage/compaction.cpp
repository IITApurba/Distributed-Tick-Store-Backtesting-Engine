#include "tickstore/storage/compaction.hpp"

#include <algorithm>

#include "tickstore/codec/block_codec.hpp"

namespace ts::storage {
namespace {

// Picks the first run of two or more adjacent small segments.
std::vector<std::size_t> pick_run(const std::vector<SegmentEntry>& entries,
                                  const CompactionOptions& options) {
    std::vector<std::size_t> run;
    std::uint64_t rows = 0;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const bool small = entries[i].rows < options.small_segment_rows;
        if (small && rows + entries[i].rows <= options.target_rows) {
            run.push_back(i);
            rows += entries[i].rows;
            continue;
        }
        if (run.size() >= 2) break;
        run.clear();
        rows = 0;
        if (small) {
            run.push_back(i);
            rows = entries[i].rows;
        }
    }
    if (run.size() < 2) run.clear();
    return run;
}

Status merge_into(const Catalog& catalog, const std::vector<std::size_t>& run,
                  SegmentWriter& writer) {
    auto backend = io::make_default_backend();
    for (const auto& symbol : catalog.symbols()) {
        std::vector<Event> events;
        for (std::size_t index : run) {
            const auto& reader = *catalog.segments()[index];
            const auto local = reader.local_symbol(symbol);
            if (!local) continue;
            std::vector<EventBatch> batches;
            TS_RETURN_IF_ERROR(reader.read_blocks(*backend, reader.select_blocks(*local, {}),
                                                  codec::kColAll, batches));
            for (const auto& b : batches) {
                for (std::size_t i = 0; i < b.size(); ++i) events.push_back(b.at(i));
            }
        }
        // Stable: equal timestamps keep segment order, matching the read path.
        std::stable_sort(events.begin(), events.end(),
                         [](const Event& a, const Event& b) { return a.ts < b.ts; });
        for (const auto& e : events) TS_RETURN_IF_ERROR(writer.append(symbol, e));
    }
    return Status::ok();
}

}  // namespace

Result<CompactionStats> compact(Catalog& catalog, CompactionOptions options) {
    CompactionStats stats;
    while (true) {
        const auto run = pick_run(catalog.entries(), options);
        if (run.empty()) return stats;
        SegmentWriter writer(options.writer);
        TS_RETURN_IF_ERROR(merge_into(catalog, run, writer));
        std::vector<std::string> remove;
        for (std::size_t i : run) remove.push_back(catalog.entries()[i].file);
        TS_RETURN_IF_ERROR(catalog.replace(remove, writer));
        stats.merged_segments += run.size();
        ++stats.new_segments;
    }
}

}  // namespace ts::storage
