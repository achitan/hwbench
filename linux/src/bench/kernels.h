#pragma once
// Memory streaming kernels. The best set for the running CPU is chosen at runtime,
// so one binary runs on any x86-64 CPU (SSE2 baseline) and uses AVX where present.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace hwbl {

struct KernelSet {
    const char* name;
    // All sizes must be multiples of 128 bytes; buffers 64-byte aligned.
    std::uint64_t (*read)(const void* src, std::size_t bytes);
    void (*writeStream)(void* dst, std::size_t bytes);              // non-temporal stores
    void (*copyStream)(void* dst, const void* src, std::size_t bytes);  // loads + non-temporal stores
};

const KernelSet& bestKernels();

// Keeps a value alive so reads are not optimised away.
void consume(std::uint64_t value);

// Runs `rounds` timed rounds (plus one warm-up) on threads pinned to `cpus`.
// setup(i) runs once per thread before timing (allocate / first-touch memory);
// work(i) is the timed body. Returns seconds per round, measured from the first
// thread's start to the last thread's finish.
std::vector<double> runPinnedTeam(const std::vector<int>& cpus, int rounds, const std::function<void(int)>& setup,
                                  const std::function<void(int)>& work);

}  // namespace hwbl
