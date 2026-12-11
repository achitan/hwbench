#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hwbl {

struct MemoryModule {
    std::string locator;       // "ChannelA-DIMM0"
    std::string manufacturer;
    std::string partNumber;
    std::uint64_t sizeBytes = 0;
    std::string typeName;      // "DDR3"
    unsigned configuredMTs = 0;
    unsigned ratedMTs = 0;
    unsigned dataWidthBits = 0;

    unsigned effectiveMTs() const { return configuredMTs ? configuredMTs : ratedMTs; }
};

struct MemoryInfo {
    std::uint64_t totalBytes = 0;     // from /proc/meminfo
    bool smbiosReadable = false;      // /sys/firmware/dmi/tables/DMI needs root
    std::vector<MemoryModule> modules;
    std::string transparentHugePages; // "always", "madvise", "never" or ""
};

MemoryInfo detectMemory();

}  // namespace hwbl
