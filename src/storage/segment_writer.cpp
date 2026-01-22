#include "tickstore/storage/segment_writer.hpp"

#include <algorithm>

#include "tickstore/codec/block_codec.hpp"
#include "tickstore/io/file.hpp"

namespace ts::storage {

SegmentWriter::SegmentWriter(WriterOptions options) : options_(options) {
    options_.block_rows = std::clamp<std::size_t>(options_.block_rows, 1, codec::kMaxBlockRows);
}

Status SegmentWriter::append(const std::string& symbol, const Event& event) {
    if (symbol.empty()) return Status::invalid("empty symbol");
    auto& batch = pending_[symbol];
    if (!batch.empty() && event.ts < batch.ts.back()) {
        return Status::invalid("out-of-order event for " + symbol);
    }
    batch.push_back(event);
    ++rows_;
    return Status::ok();
}

Result<SegmentFooter> SegmentWriter::finish(const std::string& path) {
    if (rows_ == 0) return Status::precondition("segment has no events");

    ByteWriter file;
    file.put<std::uint32_t>(kSegmentMagic);
    file.put<std::uint16_t>(kFormatVersion);
    file.put<std::uint16_t>(0);

    SegmentFooter footer;
    Sha256 hasher;
    for (auto& [name, batch] : pending_) {
        const auto local_id = static_cast<std::uint32_t>(footer.symbols.size());
        footer.symbols.push_back(name);
        batch.symbol = local_id;
        hasher.update_value<std::uint32_t>(static_cast<std::uint32_t>(name.size()));
        hasher.update(name);

        for (std::size_t begin = 0; begin < batch.size(); begin += options_.block_rows) {
            const std::size_t count = std::min(options_.block_rows, batch.size() - begin);
            ByteWriter block;
            TS_RETURN_IF_ERROR(codec::encode_block(batch, begin, count, block));

            BlockMeta meta;
            meta.offset = file.size();
            meta.length = static_cast<std::uint32_t>(block.size());
            meta.rows = static_cast<std::uint32_t>(count);
            meta.symbol = local_id;
            meta.crc = crc32c(block.bytes());
            meta.min_ts = batch.ts[begin];
            meta.max_ts = batch.ts[begin + count - 1];
            footer.blocks.push_back(meta);

            hasher.update(block.bytes());
            file.put_bytes(block.bytes());
        }
    }
    footer.content_hash = hasher.finish();

    const std::uint64_t footer_offset = file.size();
    const Bytes encoded = serialize_footer(footer);
    file.put_bytes(encoded);
    file.put<std::uint64_t>(footer_offset);
    file.put<std::uint32_t>(static_cast<std::uint32_t>(encoded.size()));
    file.put<std::uint32_t>(crc32c(encoded));
    file.put<std::uint32_t>(kSegmentMagic);

    TS_RETURN_IF_ERROR(io::write_file_atomic(path, file.bytes()));
    pending_.clear();
    rows_ = 0;
    return footer;
}

}  // namespace ts::storage
