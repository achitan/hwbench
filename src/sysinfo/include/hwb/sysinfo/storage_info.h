#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "hwb/sysinfo/pci_info.h"

namespace hwb {

struct DiskInfo {
    std::uint32_t number = 0;          // \\.\PhysicalDriveN
    std::string model;
    std::string busType;               // "NVMe", "SATA", "USB", ...
    bool isSsd = false;                // no seek penalty
    bool seekPenaltyKnown = false;
    std::uint64_t sizeBytes = 0;
    std::vector<std::wstring> mountPoints;  // fixed volumes on this disk, e.g. L"C:\\"
    std::optional<PcieLink> link;      // NVMe controller link, if any
    std::string instanceId;
};

std::vector<DiskInfo> enumerateDisks();

}  // namespace hwb
