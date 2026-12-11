#pragma once

#include <string>
#include <vector>

#include "hwb/sysinfo/cpu_info.h"
#include "hwb/sysinfo/memory_info.h"
#include "hwb/sysinfo/pci_info.h"
#include "hwb/sysinfo/storage_info.h"

namespace hwb {

struct SystemInfo {
    CpuInfo cpu;
    MemoryInfo memory;
    std::vector<PciDevice> displayDevices;
    std::vector<DiskInfo> disks;
    std::wstring tempDirectory;
};

SystemInfo collectSystemInfo();

}  // namespace hwb
