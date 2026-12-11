#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hwbl {

struct LogicalCpu {
    int id = 0;
    int package = 0;
    int core = 0;  // core_id, unique within a package
    int node = 0;  // NUMA node
};

struct CacheLevel {
    int level = 0;
    std::string type;  // "Data", "Instruction", "Unified"
    std::uint64_t sizeBytes = 0;
    int sharedBy = 1;  // logical CPUs sharing one instance
};

struct CpuInfo {
    std::string model;
    std::string vendor;
    std::vector<LogicalCpu> cpus;     // CPUs this process may run on
    std::vector<CacheLevel> caches;   // as seen by the first CPU
    int packages = 0;
    int cores = 0;
    int nodes = 0;
    bool sse2 = false, sse42 = false, avx = false, avx2 = false, avx512 = false;
    double maxMHz = 0;                // cpufreq maximum (turbo included), 0 if unknown
    std::string governor;             // cpufreq scaling governor
    std::string frequencyDriver;      // intel_pstate, acpi-cpufreq, ...

    bool hyperThreading() const { return static_cast<int>(cpus.size()) > cores; }
    // One logical CPU per physical core (the first sibling).
    std::vector<int> onePerCore() const;
    std::vector<int> allLogical() const;
    std::vector<int> nodeCpus(int node) const;
    // Data/unified cache size of a level (1, 2, 3) or 0.
    std::uint64_t cacheSize(int level) const;
    int cacheSharedBy(int level) const;
    std::string isaLabel() const;  // "SSE4.2, AVX"
};

CpuInfo detectCpu();

}  // namespace hwbl
