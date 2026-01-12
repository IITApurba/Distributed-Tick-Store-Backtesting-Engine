#include "tickstore/codec/bitpack.hpp"

#include <array>
#include <bit>
#include <cstring>
#include <utility>

#include "bitpack_avx2.hpp"
#include "tickstore/codec/simd.hpp"

namespace ts::codec {
namespace {

// Unpacks row `Row` (four values) of a group packed at `Width` bits.
template <unsigned Width, unsigned Row>
inline void unpack_row(const std::uint32_t* in, std::uint32_t* out) {
    constexpr unsigned kBit = Row * Width;
    constexpr unsigned kWord = kBit / 32;
    constexpr unsigned kShift = kBit % 32;
    constexpr std::uint32_t kMask = Width == 32 ? ~0u : (1u << (Width % 32)) - 1u;

    simd::U32x4 v = simd::shr<kShift>(simd::load(in + 4 * kWord));
    if constexpr (kShift + Width > 32) {
        v = v | simd::shl<32 - kShift>(simd::load(in + 4 * (kWord + 1)));
    }
    simd::store(out + 4 * Row, v & simd::set1(kMask));
}

template <unsigned Width, std::size_t... Rows>
void unpack_rows(const std::uint32_t* in, std::uint32_t* out, std::index_sequence<Rows...>) {
    (unpack_row<Width, static_cast<unsigned>(Rows)>(in, out), ...);
}

template <unsigned Width>
void unpack_width(const std::uint32_t* in, std::uint32_t* out) {
    if constexpr (Width == 0) {
        std::memset(out, 0, kGroupSize * sizeof(std::uint32_t));
    } else {
        unpack_rows<Width>(in, out, std::make_index_sequence<kGroupSize / 4>{});
    }
}

using UnpackFn = void (*)(const std::uint32_t*, std::uint32_t*);

template <std::size_t... W>
constexpr std::array<UnpackFn, sizeof...(W)> make_unpack_table(std::index_sequence<W...>) {
    return {&unpack_width<static_cast<unsigned>(W)>...};
}

constexpr auto kUnpack = make_unpack_table(std::make_index_sequence<33>{});

}  // namespace

unsigned bit_width_of(const std::uint32_t* values, std::size_t count) {
    std::uint32_t acc = 0;
    for (std::size_t i = 0; i < count; ++i) acc |= values[i];
    return static_cast<unsigned>(std::bit_width(acc));
}

void pack_group(const std::uint32_t* in, unsigned width, std::uint32_t* out) {
    std::memset(out, 0, packed_words(width) * sizeof(std::uint32_t));
    if (width == 0) return;
    for (std::size_t i = 0; i < kGroupSize; ++i) {
        const std::size_t lane = i % 4;
        const std::size_t bit = (i / 4) * width;
        const std::size_t word = bit / 32;
        const unsigned shift = static_cast<unsigned>(bit % 32);
        out[4 * word + lane] |= in[i] << shift;
        if (shift + width > 32) out[4 * (word + 1) + lane] |= in[i] >> (32 - shift);
    }
}

void unpack_group(const std::uint32_t* in, unsigned width, std::uint32_t* out) {
    if (width != 0 && detail::cpu_has_avx2()) {
        detail::unpack_group_avx2(in, width, out);
        return;
    }
    kUnpack[width](in, out);
}

const char* simd_backend() { return detail::cpu_has_avx2() ? "avx2" : simd::kBackend; }

}  // namespace ts::codec
