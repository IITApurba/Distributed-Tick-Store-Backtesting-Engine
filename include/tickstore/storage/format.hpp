#pragma once
// Segment file layout:
//   header  (magic, version)
//   blocks  (encoded column blocks, back to back)
//   footer  (block index + symbol dictionary)
//   trailer (footer offset, footer length, footer crc, magic)
#include <cstdint>
#include <string>
#include <vector>

#include "tickstore/common/bytes.hpp"
#include "tickstore/common/hash.hpp"
#include "tickstore/common/types.hpp"

namespace ts::storage {

inline constexpr std::uint32_t kSegmentMagic = 0x47455354;  // "TSEG"
inline constexpr std::uint16_t kFormatVersion = 1;
inline constexpr std::size_t kHeaderSize = 8;
inline constexpr std::size_t kTrailerSize = 20;

struct BlockMeta {
    std::uint64_t offset = 0;
    std::uint32_t length = 0;
    std::uint32_t rows = 0;
    std::uint32_t symbol = 0;
    std::uint32_t crc = 0;
    Timestamp min_ts = 0;
    Timestamp max_ts = 0;
};

struct SegmentFooter {
    std::vector<std::string> symbols;  // local symbol id -> name
    std::vector<BlockMeta> blocks;     // grouped by symbol, time ordered
    Digest content_hash{};             // over symbol names and block payloads

    std::uint64_t total_rows() const;
};

Bytes serialize_footer(const SegmentFooter& footer);
Status parse_footer(ByteView data, SegmentFooter& out);

}  // namespace ts::storage
