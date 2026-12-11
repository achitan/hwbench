#include "memory_kernels.h"

#include <immintrin.h>

namespace hwb::mem {

// ---- AVX2 (256-bit) ----------------------------------------------------------

__declspec(noinline) std::uint64_t readAvx2(const void* src, std::size_t bytes) {
    const auto* p = static_cast<const __m256i*>(src);
    const std::size_t n = bytes / sizeof(__m256i);
    __m256i a0 = _mm256_setzero_si256(), a1 = a0, a2 = a0, a3 = a0;
    for (std::size_t i = 0; i + 8 <= n; i += 8) {
        a0 = _mm256_xor_si256(a0, _mm256_load_si256(p + i + 0));
        a1 = _mm256_xor_si256(a1, _mm256_load_si256(p + i + 1));
        a2 = _mm256_xor_si256(a2, _mm256_load_si256(p + i + 2));
        a3 = _mm256_xor_si256(a3, _mm256_load_si256(p + i + 3));
        a0 = _mm256_xor_si256(a0, _mm256_load_si256(p + i + 4));
        a1 = _mm256_xor_si256(a1, _mm256_load_si256(p + i + 5));
        a2 = _mm256_xor_si256(a2, _mm256_load_si256(p + i + 6));
        a3 = _mm256_xor_si256(a3, _mm256_load_si256(p + i + 7));
    }
    a0 = _mm256_xor_si256(_mm256_xor_si256(a0, a1), _mm256_xor_si256(a2, a3));
    const __m128i r = _mm_xor_si128(_mm256_castsi256_si128(a0), _mm256_extracti128_si256(a0, 1));
    const std::uint64_t result = static_cast<std::uint64_t>(_mm_cvtsi128_si64(r));
    _mm256_zeroupper();
    return result;
}

__declspec(noinline) void writeAvx2(void* dst, std::size_t bytes) {
    auto* p = static_cast<__m256i*>(dst);
    const std::size_t n = bytes / sizeof(__m256i);
    const __m256i v = _mm256_set1_epi32(0x5A5A5A5A);
    for (std::size_t i = 0; i + 8 <= n; i += 8) {
        _mm256_stream_si256(p + i + 0, v);
        _mm256_stream_si256(p + i + 1, v);
        _mm256_stream_si256(p + i + 2, v);
        _mm256_stream_si256(p + i + 3, v);
        _mm256_stream_si256(p + i + 4, v);
        _mm256_stream_si256(p + i + 5, v);
        _mm256_stream_si256(p + i + 6, v);
        _mm256_stream_si256(p + i + 7, v);
    }
    _mm_sfence();
    _mm256_zeroupper();
}

__declspec(noinline) void copyAvx2(void* dst, const void* src, std::size_t bytes) {
    auto* d = static_cast<__m256i*>(dst);
    const auto* s = static_cast<const __m256i*>(src);
    const std::size_t n = bytes / sizeof(__m256i);
    for (std::size_t i = 0; i + 4 <= n; i += 4) {
        const __m256i v0 = _mm256_load_si256(s + i + 0);
        const __m256i v1 = _mm256_load_si256(s + i + 1);
        const __m256i v2 = _mm256_load_si256(s + i + 2);
        const __m256i v3 = _mm256_load_si256(s + i + 3);
        _mm256_stream_si256(d + i + 0, v0);
        _mm256_stream_si256(d + i + 1, v1);
        _mm256_stream_si256(d + i + 2, v2);
        _mm256_stream_si256(d + i + 3, v3);
    }
    _mm_sfence();
    _mm256_zeroupper();
}

// ---- SSE2 (128-bit) fallback ---------------------------------------------------

__declspec(noinline) std::uint64_t readSse2(const void* src, std::size_t bytes) {
    const auto* p = static_cast<const __m128i*>(src);
    const std::size_t n = bytes / sizeof(__m128i);
    __m128i a0 = _mm_setzero_si128(), a1 = a0, a2 = a0, a3 = a0;
    for (std::size_t i = 0; i + 4 <= n; i += 4) {
        a0 = _mm_xor_si128(a0, _mm_load_si128(p + i + 0));
        a1 = _mm_xor_si128(a1, _mm_load_si128(p + i + 1));
        a2 = _mm_xor_si128(a2, _mm_load_si128(p + i + 2));
        a3 = _mm_xor_si128(a3, _mm_load_si128(p + i + 3));
    }
    a0 = _mm_xor_si128(_mm_xor_si128(a0, a1), _mm_xor_si128(a2, a3));
    return static_cast<std::uint64_t>(_mm_cvtsi128_si64(a0));
}

__declspec(noinline) void writeSse2(void* dst, std::size_t bytes) {
    auto* p = static_cast<__m128i*>(dst);
    const std::size_t n = bytes / sizeof(__m128i);
    const __m128i v = _mm_set1_epi32(0x5A5A5A5A);
    for (std::size_t i = 0; i + 4 <= n; i += 4) {
        _mm_stream_si128(p + i + 0, v);
        _mm_stream_si128(p + i + 1, v);
        _mm_stream_si128(p + i + 2, v);
        _mm_stream_si128(p + i + 3, v);
    }
    _mm_sfence();
}

__declspec(noinline) void copySse2(void* dst, const void* src, std::size_t bytes) {
    auto* d = static_cast<__m128i*>(dst);
    const auto* s = static_cast<const __m128i*>(src);
    const std::size_t n = bytes / sizeof(__m128i);
    for (std::size_t i = 0; i + 4 <= n; i += 4) {
        const __m128i v0 = _mm_load_si128(s + i + 0);
        const __m128i v1 = _mm_load_si128(s + i + 1);
        const __m128i v2 = _mm_load_si128(s + i + 2);
        const __m128i v3 = _mm_load_si128(s + i + 3);
        _mm_stream_si128(d + i + 0, v0);
        _mm_stream_si128(d + i + 1, v1);
        _mm_stream_si128(d + i + 2, v2);
        _mm_stream_si128(d + i + 3, v3);
    }
    _mm_sfence();
}

}  // namespace hwb::mem
