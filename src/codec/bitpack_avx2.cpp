#include "bitpack_avx2.hpp"

#if defined(TS_HAVE_AVX2_KERNELS)

#include <immintrin.h>

#include <array>
#include <utility>

namespace ts::codec::detail {
namespace {

#define TS_AVX2 __attribute__((target("avx2")))

template <unsigned Width>
TS_AVX2 void unpack(const std::uint32_t* in, std::uint32_t* out) {
    constexpr std::uint32_t kMask = Width == 32 ? ~0u : (1u << (Width % 32)) - 1u;
    const __m256i mask = _mm256_set1_epi32(static_cast<int>(kMask));
    const auto load = [in](unsigned word) TS_AVX2 {
        return _mm_loadu_si128(reinterpret_cast<const __m128i*>(in + 4 * word));
    };
    for (unsigned row = 0; row < 32; row += 2) {
        const unsigned bit0 = row * Width;
        const unsigned bit1 = bit0 + Width;
        const unsigned word0 = bit0 / 32;
        const unsigned word1 = bit1 / 32;
        // The spill word is clamped to stay in bounds. When no spill is needed its
        // bits are shifted above Width (or out entirely) and removed by the mask.
        const unsigned next0 = word0 + 1 < Width ? word0 + 1 : word0;
        const unsigned next1 = word1 + 1 < Width ? word1 + 1 : word1;
        const int s0 = static_cast<int>(bit0 % 32);
        const int s1 = static_cast<int>(bit1 % 32);

        const __m256i low = _mm256_set_m128i(load(word1), load(word0));
        const __m256i high = _mm256_set_m128i(load(next1), load(next0));
        const __m256i right = _mm256_set_epi32(s1, s1, s1, s1, s0, s0, s0, s0);
        const __m256i left = _mm256_sub_epi32(_mm256_set1_epi32(32), right);
        // Variable shifts by 32 yield zero, which covers the aligned case.
        const __m256i value =
            _mm256_or_si256(_mm256_srlv_epi32(low, right), _mm256_sllv_epi32(high, left));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(out + 4 * row),
                            _mm256_and_si256(value, mask));
    }
}

using Fn = void (*)(const std::uint32_t*, std::uint32_t*);

template <std::size_t... I>
constexpr std::array<Fn, sizeof...(I)> make_table(std::index_sequence<I...>) {
    return {&unpack<static_cast<unsigned>(I) + 1>...};
}

constexpr auto kTable = make_table(std::make_index_sequence<32>{});

}  // namespace

bool cpu_has_avx2() {
    static const bool supported = __builtin_cpu_supports("avx2") != 0;
    return supported;
}

void unpack_group_avx2(const std::uint32_t* in, unsigned width, std::uint32_t* out) {
    kTable[width - 1](in, out);
}

}  // namespace ts::codec::detail

#else

namespace ts::codec::detail {
bool cpu_has_avx2() { return false; }
void unpack_group_avx2(const std::uint32_t*, unsigned, std::uint32_t*) {}
}  // namespace ts::codec::detail

#endif
