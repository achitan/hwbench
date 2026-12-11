#include "kernels.h"

#include "common/basics.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

#if defined(__x86_64__)
#include <immintrin.h>
#define HWBL_X86 1
#endif

namespace hwbl {

namespace {

#ifndef HWBL_X86
// ---- Portable fallback (non-x86 CPUs) -------------------------------------------

std::uint64_t readGeneric(const void* src, std::size_t bytes) {
    const auto* p = static_cast<const std::uint64_t*>(src);
    std::uint64_t a = 0, b = 0, c = 0, d = 0;
    for (std::size_t i = 0; i < bytes / 8; i += 4) {
        a ^= p[i];
        b ^= p[i + 1];
        c ^= p[i + 2];
        d ^= p[i + 3];
    }
    return a ^ b ^ c ^ d;
}

void writeGeneric(void* dst, std::size_t bytes) { std::memset(dst, 0x5A, bytes); }
void copyGeneric(void* dst, const void* src, std::size_t bytes) { std::memcpy(dst, src, bytes); }

#else

// ---- SSE2 (every x86-64 CPU) ----------------------------------------------------

std::uint64_t readSse2(const void* src, std::size_t bytes) {
    const auto* p = static_cast<const __m128i*>(src);
    __m128i a = _mm_setzero_si128(), b = a, c = a, d = a;
    for (std::size_t i = 0; i < bytes / 16; i += 8) {
        a = _mm_xor_si128(a, _mm_load_si128(p + i));
        b = _mm_xor_si128(b, _mm_load_si128(p + i + 1));
        c = _mm_xor_si128(c, _mm_load_si128(p + i + 2));
        d = _mm_xor_si128(d, _mm_load_si128(p + i + 3));
        a = _mm_xor_si128(a, _mm_load_si128(p + i + 4));
        b = _mm_xor_si128(b, _mm_load_si128(p + i + 5));
        c = _mm_xor_si128(c, _mm_load_si128(p + i + 6));
        d = _mm_xor_si128(d, _mm_load_si128(p + i + 7));
    }
    const __m128i x = _mm_xor_si128(_mm_xor_si128(a, b), _mm_xor_si128(c, d));
    return static_cast<std::uint64_t>(_mm_cvtsi128_si64(x));
}

void writeSse2(void* dst, std::size_t bytes) {
    auto* p = static_cast<__m128i*>(dst);
    const __m128i v = _mm_set1_epi32(0x5A5A5A5A);
    for (std::size_t i = 0; i < bytes / 16; i += 8) {
        _mm_stream_si128(p + i, v);
        _mm_stream_si128(p + i + 1, v);
        _mm_stream_si128(p + i + 2, v);
        _mm_stream_si128(p + i + 3, v);
        _mm_stream_si128(p + i + 4, v);
        _mm_stream_si128(p + i + 5, v);
        _mm_stream_si128(p + i + 6, v);
        _mm_stream_si128(p + i + 7, v);
    }
    _mm_sfence();
}

void copySse2(void* dst, const void* src, std::size_t bytes) {
    auto* d = static_cast<__m128i*>(dst);
    const auto* s = static_cast<const __m128i*>(src);
    for (std::size_t i = 0; i < bytes / 16; i += 8) {
        const __m128i v0 = _mm_load_si128(s + i), v1 = _mm_load_si128(s + i + 1), v2 = _mm_load_si128(s + i + 2),
                      v3 = _mm_load_si128(s + i + 3), v4 = _mm_load_si128(s + i + 4), v5 = _mm_load_si128(s + i + 5),
                      v6 = _mm_load_si128(s + i + 6), v7 = _mm_load_si128(s + i + 7);
        _mm_stream_si128(d + i, v0);
        _mm_stream_si128(d + i + 1, v1);
        _mm_stream_si128(d + i + 2, v2);
        _mm_stream_si128(d + i + 3, v3);
        _mm_stream_si128(d + i + 4, v4);
        _mm_stream_si128(d + i + 5, v5);
        _mm_stream_si128(d + i + 6, v6);
        _mm_stream_si128(d + i + 7, v7);
    }
    _mm_sfence();
}

// ---- AVX (Sandy Bridge / Bulldozer and newer; float ops need only AVX1) ---------

__attribute__((target("avx"))) std::uint64_t readAvx(const void* src, std::size_t bytes) {
    const auto* p = static_cast<const float*>(src);
    __m256 a = _mm256_setzero_ps(), b = a, c = a, d = a;
    for (std::size_t i = 0; i < bytes / 4; i += 32) {
        a = _mm256_xor_ps(a, _mm256_load_ps(p + i));
        b = _mm256_xor_ps(b, _mm256_load_ps(p + i + 8));
        c = _mm256_xor_ps(c, _mm256_load_ps(p + i + 16));
        d = _mm256_xor_ps(d, _mm256_load_ps(p + i + 24));
    }
    const __m256 x = _mm256_xor_ps(_mm256_xor_ps(a, b), _mm256_xor_ps(c, d));
    alignas(32) std::uint64_t lanes[4];
    _mm256_store_ps(reinterpret_cast<float*>(lanes), x);
    _mm256_zeroupper();
    return lanes[0] ^ lanes[1] ^ lanes[2] ^ lanes[3];
}

__attribute__((target("avx"))) void writeAvx(void* dst, std::size_t bytes) {
    auto* p = static_cast<float*>(dst);
    const __m256 v = _mm256_castsi256_ps(_mm256_set1_epi32(0x5A5A5A5A));
    for (std::size_t i = 0; i < bytes / 4; i += 32) {
        _mm256_stream_ps(p + i, v);
        _mm256_stream_ps(p + i + 8, v);
        _mm256_stream_ps(p + i + 16, v);
        _mm256_stream_ps(p + i + 24, v);
    }
    _mm_sfence();
    _mm256_zeroupper();
}

__attribute__((target("avx"))) void copyAvx(void* dst, const void* src, std::size_t bytes) {
    auto* d = static_cast<float*>(dst);
    const auto* s = static_cast<const float*>(src);
    for (std::size_t i = 0; i < bytes / 4; i += 32) {
        const __m256 v0 = _mm256_load_ps(s + i), v1 = _mm256_load_ps(s + i + 8), v2 = _mm256_load_ps(s + i + 16),
                     v3 = _mm256_load_ps(s + i + 24);
        _mm256_stream_ps(d + i, v0);
        _mm256_stream_ps(d + i + 8, v1);
        _mm256_stream_ps(d + i + 16, v2);
        _mm256_stream_ps(d + i + 24, v3);
    }
    _mm_sfence();
    _mm256_zeroupper();
}

#endif  // HWBL_X86

std::atomic<std::uint64_t> g_sink{0};

}  // namespace

const KernelSet& bestKernels() {
#ifdef HWBL_X86
    static const KernelSet avx{"AVX", readAvx, writeAvx, copyAvx};
    static const KernelSet sse2{"SSE2", readSse2, writeSse2, copySse2};
    // HWBENCH_KERNELS=sse2 forces the pre-AVX kernels (for comparisons and testing).
    const char* forced = std::getenv("HWBENCH_KERNELS");
    if (forced && std::string(forced) == "sse2") return sse2;
    __builtin_cpu_init();
    if (__builtin_cpu_supports("avx")) return avx;
    return sse2;
#else
    static const KernelSet generic{"generic C++", readGeneric, writeGeneric, copyGeneric};
    return generic;
#endif
}

void consume(std::uint64_t value) { g_sink.fetch_xor(value, std::memory_order_relaxed); }

std::vector<double> runPinnedTeam(const std::vector<int>& cpus, int rounds, const std::function<void(int)>& setup,
                                  const std::function<void(int)>& work) {
    const int n = static_cast<int>(cpus.size());
    const int total = rounds + 1;  // round 0 is a warm-up
    std::vector<double> start(static_cast<std::size_t>(n * total)), end(start.size());
    Barrier barrier(n);
    std::vector<std::thread> threads;
    for (int t = 0; t < n; ++t) {
        threads.emplace_back([&, t] {
            pinCurrentThread(cpus[static_cast<std::size_t>(t)]);
            setup(t);
            for (int r = 0; r < total; ++r) {
                barrier.arriveAndWait();
                start[static_cast<std::size_t>(r * n + t)] = nowSeconds();
                work(t);
                end[static_cast<std::size_t>(r * n + t)] = nowSeconds();
            }
            barrier.arriveAndWait();
        });
    }
    for (auto& th : threads) th.join();

    std::vector<double> seconds;
    for (int r = 1; r < total; ++r) {
        const auto b = static_cast<std::size_t>(r * n);
        const double first = *std::min_element(start.begin() + static_cast<std::ptrdiff_t>(b), start.begin() + static_cast<std::ptrdiff_t>(b + n));
        const double last = *std::max_element(end.begin() + static_cast<std::ptrdiff_t>(b), end.begin() + static_cast<std::ptrdiff_t>(b + n));
        seconds.push_back(last - first);
    }
    return seconds;
}

}  // namespace hwbl
