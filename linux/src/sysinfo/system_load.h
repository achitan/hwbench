#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hwbl {

struct AppUsage {
    std::string name;            // executable name; all kernel threads are grouped as "[kernel]"
    int processes = 0;
    double cpuPercent = 0;       // share of all logical CPUs
    std::uint64_t memoryBytes = 0;     // resident anonymous memory (RssAnon), roughly "private"
    bool usesGpu = false;        // has a GPU device node open (/dev/nvidia*, /dev/dri/*)
    std::uint64_t gpuMemoryBytes = 0;  // from NVML, when the driver reports it
};

struct SystemLoad {
    double sampleSeconds = 0;
    double totalCpuPercent = 0;
    std::uint64_t memoryInUseBytes = 0;
    std::uint64_t memoryTotalBytes = 0;
    double loadAverage1 = 0;
    bool nvmlAvailable = false;        // per-process GPU memory known
    double gpuUtilizationPercent = -1; // whole-GPU, NVML; -1 = not supported
    int hiddenProcesses = 0;           // other users' processes whose details need root
    std::vector<AppUsage> apps;
};

SystemLoad sampleSystemLoad(double seconds, int excludePid);

}  // namespace hwbl
