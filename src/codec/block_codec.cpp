#include "tickstore/codec/block_codec.hpp"

#include <algorithm>
#include <vector>

#include "tickstore/codec/column_codec.hpp"

namespace ts::codec {
namespace {
constexpr std::size_t kColumnCount = 4;
}

// Layout: u32 rows, u32 symbol, u32 column_size[4], column payloads.
Status encode_block(const EventBatch& batch, std::size_t begin, std::size_t count,
                    ByteWriter& out) {
    if (count == 0 || count > kMaxBlockRows || begin + count > batch.size()) {
        return Status::invalid("bad block row range");
    }
    std::vector<std::int64_t> scratch(count);
    ByteWriter columns[kColumnCount];

    for (std::size_t i = 0; i < count; ++i) scratch[i] = batch.ts[begin + i];
    encode_column_auto(scratch, columns[0]);
    for (std::size_t i = 0; i < count; ++i) scratch[i] = batch.price[begin + i];
    encode_column_auto(scratch, columns[1]);
    for (std::size_t i = 0; i < count; ++i) scratch[i] = batch.qty[begin + i];
    encode_column_auto(scratch, columns[2]);
    for (std::size_t i = 0; i < count; ++i) scratch[i] = batch.flags[begin + i];
    encode_column(scratch, Transform::kNone, columns[3]);

    out.put<std::uint32_t>(static_cast<std::uint32_t>(count));
    out.put<std::uint32_t>(batch.symbol);
    for (const auto& c : columns) out.put<std::uint32_t>(static_cast<std::uint32_t>(c.size()));
    for (const auto& c : columns) out.put_bytes(c.bytes());
    return Status::ok();
}

Status decode_block(ByteView data, unsigned columns, EventBatch& out) {
    ByteReader reader(data);
    std::uint32_t rows = 0;
    std::uint32_t symbol = 0;
    std::uint32_t sizes[kColumnCount] = {};
    TS_RETURN_IF_ERROR(reader.get(rows));
    TS_RETURN_IF_ERROR(reader.get(symbol));
    for (auto& s : sizes) TS_RETURN_IF_ERROR(reader.get(s));
    if (rows == 0 || rows > kMaxBlockRows) return Status::corruption("bad block row count");

    out.symbol = symbol;
    out.resize(rows);
    std::vector<std::int64_t> scratch(rows);

    for (std::size_t col = 0; col < kColumnCount; ++col) {
        ByteView payload;
        TS_RETURN_IF_ERROR(reader.get_view(sizes[col], payload));
        const bool wanted = (columns & (1u << col)) != 0;
        if (wanted) {
            ByteReader column_reader(payload);
            TS_RETURN_IF_ERROR(decode_column(column_reader, scratch));
        } else {
            std::fill(scratch.begin(), scratch.end(), 0);
        }
        switch (col) {
            case 0:
                std::copy(scratch.begin(), scratch.end(), out.ts.begin());
                break;
            case 1:
                std::copy(scratch.begin(), scratch.end(), out.price.begin());
                break;
            case 2:
                for (std::size_t i = 0; i < rows; ++i) {
                    out.qty[i] = static_cast<Quantity>(scratch[i]);
                }
                break;
            default:
                for (std::size_t i = 0; i < rows; ++i) {
                    out.flags[i] = static_cast<std::uint8_t>(scratch[i]);
                }
                break;
        }
    }
    return Status::ok();
}

}  // namespace ts::codec
