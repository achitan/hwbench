#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hwb {

// Resource use of one application (all processes with the same executable name).
struct AppUsage {
    std::string name;                  // e.g. "chrome.exe"
    int processes = 0;
    double cpuPercent = 0.0;           // share of all logical CPUs, like Task Manager
    std::uint64_t memoryBytes = 0;     // private working set (Task Manager's "Memory")
    double gpuPercent = 0.0;           // busiest GPU engine, like Task Manager's "GPU"
    std::uint64_t gpuMemoryBytes = 0;  // dedicated GPU memory
};

// What the rest of the system was doing while hwbench ran: benchmarks are often run on a
// working machine, and other applications compete for the same CPU, RAM and GPU.
struct SystemLoad {
    double sampleSeconds = 0.0;
    double totalCpuPercent = 0.0;
    std::uint64_t memoryInUseBytes = 0;
    std::uint64_t memoryTotalBytes = 0;
    bool gpuCountersAvailable = false;  // GPU counters need Windows 10 1709+ and a WDDM 2.x driver
    std::vector<AppUsage> apps;         // every application seen, unsorted
};

// Samples for `seconds` (blocking). Processes with PID `excludePid` are ignored.
SystemLoad sampleSystemLoad(double seconds, std::uint32_t excludePid);

}  // namespace hwb
