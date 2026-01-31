#include "tickstore/query/cursor.hpp"

#include <algorithm>

namespace ts::query {

SymbolCursor::SymbolCursor(const storage::Catalog& catalog, const std::string& symbol,
                           SymbolId symbol_id, io::IoBackend& backend, ScanOptions options)
    : backend_(backend), options_(options), symbol_id_(symbol_id) {
    options_.columns |= codec::kColTs;  // ordering needs timestamps
    options_.prefetch_blocks = std::max<std::size_t>(1, options_.prefetch_blocks);
    for (const auto& reader : catalog.segments()) {
        const auto local = reader->local_symbol(symbol);
        if (!local) continue;
        auto blocks = reader->select_blocks(*local, options_.range);
        if (blocks.empty()) continue;
        Source source;
        source.reader = reader;
        source.blocks = std::move(blocks);
        sources_.push_back(std::move(source));
    }
}

// Positions the source on its next in-range row, loading blocks as needed.
bool SymbolCursor::fill(Source& s) {
    while (status_.is_ok()) {
        if (s.batch < s.loaded.size()) {
            const EventBatch& b = s.loaded[s.batch];
            if (s.row < b.size() && b.ts[s.row] < options_.range.begin) {
                s.row = static_cast<std::size_t>(
                    std::lower_bound(b.ts.begin(), b.ts.end(), options_.range.begin) -
                    b.ts.begin());
            }
            if (s.row < b.size()) return b.ts[s.row] < options_.range.end;
            ++s.batch;
            s.row = 0;
            continue;
        }
        if (s.next_block >= s.blocks.size()) return false;
        const std::size_t n =
            std::min(options_.prefetch_blocks, s.blocks.size() - s.next_block);
        const auto first = s.blocks.begin() + static_cast<std::ptrdiff_t>(s.next_block);
        const std::vector<std::size_t> wanted(first, first + static_cast<std::ptrdiff_t>(n));
        status_ = s.reader->read_blocks(backend_, wanted, options_.columns, s.loaded);
        s.next_block += n;
        s.batch = 0;
        s.row = 0;
    }
    return false;
}

SymbolCursor::Source* SymbolCursor::earliest() {
    Source* best = nullptr;
    Timestamp best_ts = 0;
    for (auto& s : sources_) {
        if (!fill(s)) continue;
        const Timestamp t = s.loaded[s.batch].ts[s.row];
        if (best == nullptr || t < best_ts) {  // ties go to the earlier segment
            best = &s;
            best_ts = t;
        }
    }
    return status_.is_ok() ? best : nullptr;
}

void SymbolCursor::advance(Source& s) {
    ++s.row;
    ++consumed_;
}

bool SymbolCursor::next(Event& out) {
    Source* s = earliest();
    if (s == nullptr) return false;
    out = s->loaded[s->batch].at(s->row);
    out.symbol = symbol_id_;
    advance(*s);
    return true;
}

Status SymbolCursor::skip(std::uint64_t count) {
    // With one source and an unbounded start, unread blocks can be skipped by row count.
    if (sources_.size() == 1 && options_.range.begin == kMinTimestamp && consumed_ == 0) {
        Source& s = sources_.front();
        while (s.next_block < s.blocks.size()) {
            const auto& meta = s.reader->footer().blocks[s.blocks[s.next_block]];
            if (meta.rows > count || meta.max_ts >= options_.range.end) break;
            count -= meta.rows;
            consumed_ += meta.rows;
            ++s.next_block;
        }
    }
    Event ignored;
    while (count > 0 && next(ignored)) --count;
    TS_RETURN_IF_ERROR(status_);
    if (count > 0) return Status::precondition("skip past end of stream");
    return Status::ok();
}

}  // namespace ts::query
