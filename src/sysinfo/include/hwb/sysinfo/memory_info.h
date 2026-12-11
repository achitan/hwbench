#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hwb {

// One populated memory device from SMBIOS type 17.
struct MemoryModule {
    std::string locator;
    std::string manufacturer;
    std::string partNumber;
    std::string typeName;            // "DDR4", "LPDDR5", ...
    std::uint64_t sizeBytes = 0;
    std::uint32_t ratedMTs = 0;      // max speed the module supports (MT/s)
    std::uint32_t configuredMTs = 0; // speed it is actually running at (MT/s)
    std::uint32_t dataWidthBits = 0;
};

struct MemoryInfo {
    std::uint64_t totalPhysicalBytes = 0;
    std::vector<MemoryModule> modules;
};

MemoryInfo collectMemoryInfo();

}  // namespace hwb
