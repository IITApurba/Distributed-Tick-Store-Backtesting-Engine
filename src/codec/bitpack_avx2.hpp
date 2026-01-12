#pragma once
// AVX2 unpack kernels, selected at run time. Same on-disk layout as the 128-bit path:
// each 256-bit register decodes two consecutive rows (eight values).
#include <cstdint>

#if (defined(__x86_64__) || defined(_M_X64)) && !defined(TICKSTORE_FORCE_SCALAR)
#define TS_HAVE_AVX2_KERNELS 1
#endif

namespace ts::codec::detail {

bool cpu_has_avx2();
// Requires cpu_has_avx2() and 1 <= width <= 32.
void unpack_group_avx2(const std::uint32_t* in, unsigned width, std::uint32_t* out);

}  // namespace ts::codec::detail
