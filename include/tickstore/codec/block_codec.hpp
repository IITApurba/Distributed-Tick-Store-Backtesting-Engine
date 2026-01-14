#pragma once
// A block is up to kMaxBlockRows events of one symbol, stored column by column.
#include <cstdint>

#include "tickstore/common/bytes.hpp"
#include "tickstore/common/types.hpp"

namespace ts::codec {

inline constexpr std::size_t kMaxBlockRows = 8192;

// Projection mask: decode only the columns a query needs.
enum Columns : unsigned {
    kColTs = 1u << 0,
    kColPrice = 1u << 1,
    kColQty = 1u << 2,
    kColFlags = 1u << 3,
    kColAll = kColTs | kColPrice | kColQty | kColFlags,
};

Status encode_block(const EventBatch& batch, std::size_t begin, std::size_t count, ByteWriter& out);

// Unrequested columns are zero-filled so the batch stays rectangular.
Status decode_block(ByteView data, unsigned columns, EventBatch& out);

}  // namespace ts::codec
