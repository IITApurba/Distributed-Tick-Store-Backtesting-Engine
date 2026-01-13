#pragma once
// Integer column codec: transform (raw / delta / delta-of-delta), zigzag, then per-group
// frame-of-reference + bit packing.
#include <cstdint>
#include <span>

#include "tickstore/common/bytes.hpp"

namespace ts::codec {

enum class Transform : std::uint8_t { kNone = 0, kDelta = 1, kDeltaOfDelta = 2 };

inline std::uint64_t zigzag_encode(std::int64_t v) {
    return (static_cast<std::uint64_t>(v) << 1) ^ static_cast<std::uint64_t>(v >> 63);
}
inline std::int64_t zigzag_decode(std::uint64_t v) {
    return static_cast<std::int64_t>((v >> 1) ^ (~(v & 1) + 1));
}

// Appends the encoded column to `out`. The value count is stored by the caller.
void encode_column(std::span<const std::int64_t> values, Transform transform, ByteWriter& out);

// Decodes exactly out.size() values.
Status decode_column(ByteReader& in, std::span<std::int64_t> out);

// Tries every transform and keeps the smallest encoding.
void encode_column_auto(std::span<const std::int64_t> values, ByteWriter& out);

}  // namespace ts::codec
