#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hwb {

struct LogicalProcessor {
    std::uint16_t group = 0;   // Windows processor group
    std::uint8_t number = 0;   // index within the group
    int package = 0;           // physical CPU socket
    int numaNode = 0;
    int core = 0;              // physical core index
    int efficiencyClass = 0;   // higher = more performant (hybrid CPUs: P-cores > E-cores)
};

struct CpuInfo {
    std::string brand;
    std::string vendor;
    int packages = 0;
    int physicalCores = 0;
    int logicalProcessors = 0;
    int numaNodes = 0;
    bool hybrid = false;
    bool hasAvx2 = false;
    bool hasAvx512f = false;
    std::uint64_t l3Bytes = 0;  // summed over all L3 instances
    std::vector<LogicalProcessor> processors;
};

CpuInfo collectCpuInfo();

}  // namespace hwb
