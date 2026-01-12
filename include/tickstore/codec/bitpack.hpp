#pragma once
// Vertical (4-lane interleaved) bit packing of 128-value groups.
// Value i lives in lane i % 4, so one vector shift/mask decodes four values at once.
#include <cstddef>
#include <cstdint>

namespace ts::codec {

inline constexpr std::size_t kGroupSize = 128;

// Number of 32-bit words produced for one group at the given bit width.
inline constexpr std::size_t packed_words(unsigned width) { return std::size_t{4} * width; }

unsigned bit_width_of(const std::uint32_t* values, std::size_t count);

// `in` holds kGroupSize values that fit in `width` bits; `out` holds packed_words(width).
void pack_group(const std::uint32_t* in, unsigned width, std::uint32_t* out);
void unpack_group(const std::uint32_t* in, unsigned width, std::uint32_t* out);

const char* simd_backend();

}  // namespace ts::codec
