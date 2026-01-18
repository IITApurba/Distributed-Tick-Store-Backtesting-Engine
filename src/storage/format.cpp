#include "tickstore/storage/format.hpp"

#include <algorithm>

namespace ts::storage {

std::uint64_t SegmentFooter::total_rows() const {
    std::uint64_t total = 0;
    for (const auto& b : blocks) total += b.rows;
    return total;
}

Bytes serialize_footer(const SegmentFooter& footer) {
    ByteWriter w;
    w.put<std::uint32_t>(static_cast<std::uint32_t>(footer.symbols.size()));
    for (const auto& s : footer.symbols) w.put_string(s);
    w.put<std::uint32_t>(static_cast<std::uint32_t>(footer.blocks.size()));
    for (const auto& b : footer.blocks) {
        w.put(b.offset);
        w.put(b.length);
        w.put(b.rows);
        w.put(b.symbol);
        w.put(b.crc);
        w.put(b.min_ts);
        w.put(b.max_ts);
    }
    w.put_bytes(footer.content_hash);
    return w.take();
}

Status parse_footer(ByteView data, SegmentFooter& out) {
    ByteReader r(data);
    std::uint32_t symbol_count = 0;
    TS_RETURN_IF_ERROR(r.get(symbol_count));
    // Each entry takes at least four bytes, which bounds a corrupt count.
    if (symbol_count > r.remaining() / 4) return Status::corruption("bad symbol count");
    out.symbols.assign(symbol_count, {});
    for (auto& s : out.symbols) TS_RETURN_IF_ERROR(r.get_string(s));

    std::uint32_t block_count = 0;
    TS_RETURN_IF_ERROR(r.get(block_count));
    constexpr std::size_t kBlockMetaSize = 8 + 4 * 4 + 2 * 8;
    if (block_count > r.remaining() / kBlockMetaSize) {
        return Status::corruption("bad block count");
    }
    out.blocks.assign(block_count, {});
    for (auto& b : out.blocks) {
        TS_RETURN_IF_ERROR(r.get(b.offset));
        TS_RETURN_IF_ERROR(r.get(b.length));
        TS_RETURN_IF_ERROR(r.get(b.rows));
        TS_RETURN_IF_ERROR(r.get(b.symbol));
        TS_RETURN_IF_ERROR(r.get(b.crc));
        TS_RETURN_IF_ERROR(r.get(b.min_ts));
        TS_RETURN_IF_ERROR(r.get(b.max_ts));
        if (b.symbol >= out.symbols.size()) return Status::corruption("bad block symbol");
    }
    ByteView hash;
    TS_RETURN_IF_ERROR(r.get_view(out.content_hash.size(), hash));
    std::copy(hash.begin(), hash.end(), out.content_hash.begin());
    return Status::ok();
}

}  // namespace ts::storage
