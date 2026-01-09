#pragma once
// Four-lane uint32 vector over NEON, SSE2 or plain C++.
#include <cstdint>

#if defined(__ARM_NEON) && !defined(TICKSTORE_FORCE_SCALAR)
#include <arm_neon.h>
#define TS_SIMD_NEON 1
#elif defined(__SSE2__) && !defined(TICKSTORE_FORCE_SCALAR)
#include <emmintrin.h>
#define TS_SIMD_SSE2 1
#endif

namespace ts::simd {

#if defined(TS_SIMD_NEON)

struct U32x4 {
    uint32x4_t v;
};
inline constexpr const char* kBackend = "neon";
inline U32x4 load(const std::uint32_t* p) { return {vld1q_u32(p)}; }
inline void store(std::uint32_t* p, U32x4 a) { vst1q_u32(p, a.v); }
inline U32x4 set1(std::uint32_t x) { return {vdupq_n_u32(x)}; }
inline U32x4 operator&(U32x4 a, U32x4 b) { return {vandq_u32(a.v, b.v)}; }
inline U32x4 operator|(U32x4 a, U32x4 b) { return {vorrq_u32(a.v, b.v)}; }
template <int N>
inline U32x4 shr(U32x4 a) {
    if constexpr (N == 0) return a;
    else if constexpr (N >= 32) return set1(0);
    else return {vshrq_n_u32(a.v, N)};
}
template <int N>
inline U32x4 shl(U32x4 a) {
    if constexpr (N == 0) return a;
    else if constexpr (N >= 32) return set1(0);
    else return {vshlq_n_u32(a.v, N)};
}

#elif defined(TS_SIMD_SSE2)

struct U32x4 {
    __m128i v;
};
inline constexpr const char* kBackend = "sse2";
inline U32x4 load(const std::uint32_t* p) {
    return {_mm_loadu_si128(reinterpret_cast<const __m128i*>(p))};
}
inline void store(std::uint32_t* p, U32x4 a) {
    _mm_storeu_si128(reinterpret_cast<__m128i*>(p), a.v);
}
inline U32x4 set1(std::uint32_t x) { return {_mm_set1_epi32(static_cast<int>(x))}; }
inline U32x4 operator&(U32x4 a, U32x4 b) { return {_mm_and_si128(a.v, b.v)}; }
inline U32x4 operator|(U32x4 a, U32x4 b) { return {_mm_or_si128(a.v, b.v)}; }
template <int N>
inline U32x4 shr(U32x4 a) {
    if constexpr (N == 0) return a;
    else if constexpr (N >= 32) return set1(0);
    else return {_mm_srli_epi32(a.v, N)};
}
template <int N>
inline U32x4 shl(U32x4 a) {
    if constexpr (N == 0) return a;
    else if constexpr (N >= 32) return set1(0);
    else return {_mm_slli_epi32(a.v, N)};
}

#else

struct U32x4 {
    std::uint32_t v[4];
};
inline constexpr const char* kBackend = "scalar";
inline U32x4 load(const std::uint32_t* p) { return {{p[0], p[1], p[2], p[3]}}; }
inline void store(std::uint32_t* p, U32x4 a) {
    for (int i = 0; i < 4; ++i) p[i] = a.v[i];
}
inline U32x4 set1(std::uint32_t x) { return {{x, x, x, x}}; }
inline U32x4 operator&(U32x4 a, U32x4 b) {
    for (int i = 0; i < 4; ++i) a.v[i] &= b.v[i];
    return a;
}
inline U32x4 operator|(U32x4 a, U32x4 b) {
    for (int i = 0; i < 4; ++i) a.v[i] |= b.v[i];
    return a;
}
template <int N>
inline U32x4 shr(U32x4 a) {
    if constexpr (N > 0) {
        for (int i = 0; i < 4; ++i) a.v[i] = N >= 32 ? 0 : a.v[i] >> (N & 31);
    }
    return a;
}
template <int N>
inline U32x4 shl(U32x4 a) {
    if constexpr (N > 0) {
        for (int i = 0; i < 4; ++i) a.v[i] = N >= 32 ? 0 : a.v[i] << (N & 31);
    }
    return a;
}

#endif

}  // namespace ts::simd
