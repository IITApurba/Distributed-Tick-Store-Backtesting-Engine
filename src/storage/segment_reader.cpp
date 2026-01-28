#include "tickstore/storage/segment_reader.hpp"

#include <algorithm>

#include "tickstore/codec/block_codec.hpp"

namespace ts::storage {

SegmentReader::SegmentReader(io::File file, SegmentFooter footer, ReaderOptions options)
    : file_(std::move(file)), footer_(std::move(footer)), options_(options) {}

Result<std::shared_ptr<SegmentReader>> SegmentReader::open(const std::string& path,
                                                           ReaderOptions options) {
    // Metadata is read buffered; only block data uses direct I/O.
    TS_ASSIGN_OR_RETURN(io::File meta, io::File::open_read(path));
    TS_ASSIGN_OR_RETURN(const std::uint64_t size, meta.size());
    if (size < kHeaderSize + kTrailerSize) return Status::corruption("segment too small: " + path);

    std::uint8_t header[kHeaderSize];
    TS_RETURN_IF_ERROR(meta.read_exact(0, header, sizeof(header)));
    ByteReader hr(ByteView(header, sizeof(header)));
    std::uint32_t magic = 0;
    std::uint16_t version = 0;
    TS_RETURN_IF_ERROR(hr.get(magic));
    TS_RETURN_IF_ERROR(hr.get(version));
    if (magic != kSegmentMagic) return Status::corruption("bad magic: " + path);
    if (version != kFormatVersion) return Status::unsupported("unknown version: " + path);

    std::uint8_t trailer[kTrailerSize];
    TS_RETURN_IF_ERROR(meta.read_exact(size - kTrailerSize, trailer, sizeof(trailer)));
    ByteReader tr(ByteView(trailer, sizeof(trailer)));
    std::uint64_t footer_offset = 0;
    std::uint32_t footer_length = 0;
    std::uint32_t footer_crc = 0;
    TS_RETURN_IF_ERROR(tr.get(footer_offset));
    TS_RETURN_IF_ERROR(tr.get(footer_length));
    TS_RETURN_IF_ERROR(tr.get(footer_crc));
    TS_RETURN_IF_ERROR(tr.get(magic));
    const std::uint64_t footer_end = size - kTrailerSize;
    if (magic != kSegmentMagic || footer_offset < kHeaderSize || footer_offset > footer_end ||
        footer_length != footer_end - footer_offset) {
        return Status::corruption("bad trailer: " + path);
    }

    Bytes encoded(footer_length);
    TS_RETURN_IF_ERROR(meta.read_exact(footer_offset, encoded.data(), encoded.size()));
    if (crc32c(encoded) != footer_crc) return Status::corruption("footer crc mismatch: " + path);
    SegmentFooter footer;
    TS_RETURN_IF_ERROR(parse_footer(encoded, footer));
    for (const auto& b : footer.blocks) {
        if (b.offset < kHeaderSize || b.offset > footer_offset ||
            b.length > footer_offset - b.offset) {
            return Status::corruption("block out of bounds: " + path);
        }
    }

    TS_ASSIGN_OR_RETURN(io::File data, io::File::open_read(path, options.direct_io));
    return std::shared_ptr<SegmentReader>(
        new SegmentReader(std::move(data), std::move(footer), options));
}

std::optional<std::uint32_t> SegmentReader::local_symbol(const std::string& name) const {
    const auto it = std::lower_bound(footer_.symbols.begin(), footer_.symbols.end(), name);
    if (it == footer_.symbols.end() || *it != name) return std::nullopt;
    return static_cast<std::uint32_t>(it - footer_.symbols.begin());
}

std::vector<std::size_t> SegmentReader::select_blocks(std::uint32_t local_symbol,
                                                      TimeRange range) const {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < footer_.blocks.size(); ++i) {
        const auto& b = footer_.blocks[i];
        if (b.symbol == local_symbol && range.overlaps(b.min_ts, b.max_ts)) out.push_back(i);
    }
    return out;
}

// Each block is widened to aligned boundaries so the same path serves O_DIRECT.
Status SegmentReader::load_raw(io::IoBackend& backend, const std::vector<std::size_t>& indices,
                               io::AlignedBuffer& buffer, std::vector<ByteView>& views) const {
    std::vector<io::ReadRequest> requests(indices.size());
    std::vector<std::size_t> starts(indices.size());
    std::size_t total = 0;
    for (std::size_t i = 0; i < indices.size(); ++i) {
        if (indices[i] >= footer_.blocks.size()) return Status::invalid("block index");
        const auto& b = footer_.blocks[indices[i]];
        const std::uint64_t begin = io::align_down(b.offset, io::kDirectAlignment);
        const std::uint64_t end = io::align_up(b.offset + b.length, io::kDirectAlignment);
        requests[i].offset = begin;
        requests[i].length = static_cast<std::size_t>(end - begin);
        requests[i].valid = static_cast<std::size_t>(b.offset + b.length - begin);
        starts[i] = total;
        total += requests[i].length;
    }
    buffer.reset(total);
    for (std::size_t i = 0; i < indices.size(); ++i) requests[i].dest = buffer.data() + starts[i];
    TS_RETURN_IF_ERROR(backend.read_batch(file_, requests));

    views.clear();
    for (std::size_t i = 0; i < indices.size(); ++i) {
        const auto& b = footer_.blocks[indices[i]];
        const std::size_t skew = static_cast<std::size_t>(b.offset - requests[i].offset);
        views.emplace_back(requests[i].dest + skew, b.length);
        if (options_.verify_checksums && crc32c(views.back()) != b.crc) {
            return Status::corruption("block crc mismatch in " + path());
        }
    }
    return Status::ok();
}

Status SegmentReader::read_blocks(io::IoBackend& backend, const std::vector<std::size_t>& indices,
                                  unsigned columns, std::vector<EventBatch>& out) const {
    out.resize(indices.size());
    if (indices.empty()) return Status::ok();
    io::AlignedBuffer buffer;
    std::vector<ByteView> views;
    TS_RETURN_IF_ERROR(load_raw(backend, indices, buffer, views));
    for (std::size_t i = 0; i < views.size(); ++i) {
        TS_RETURN_IF_ERROR(codec::decode_block(views[i], columns, out[i]));
        if (out[i].size() != footer_.blocks[indices[i]].rows) {
            return Status::corruption("row count mismatch in " + path());
        }
    }
    return Status::ok();
}

Status SegmentReader::verify(io::IoBackend& backend) const {
    Sha256 hasher;
    std::uint32_t current = ~0u;
    io::AlignedBuffer buffer;
    std::vector<ByteView> views;
    for (std::size_t i = 0; i < footer_.blocks.size(); ++i) {
        const auto symbol = footer_.blocks[i].symbol;
        if (symbol != current) {
            current = symbol;
            const auto& name = footer_.symbols[symbol];
            hasher.update_value<std::uint32_t>(static_cast<std::uint32_t>(name.size()));
            hasher.update(name);
        }
        TS_RETURN_IF_ERROR(load_raw(backend, {i}, buffer, views));
        hasher.update(views.front());
    }
    if (hasher.finish() != footer_.content_hash) {
        return Status::corruption("content hash mismatch: " + path());
    }
    return Status::ok();
}

}  // namespace ts::storage
