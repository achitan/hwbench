#pragma once

#include "cpu_info.h"
#include "memory_info.h"
#include "pci_info.h"
#include "storage_info.h"

#include <string>
#include <vector>

namespace hwbl {

struct SystemInfo {
    std::string hostName;
    std::string osName;          // PRETTY_NAME from /etc/os-release
    std::string kernel;          // uname -r
    std::string nvidiaDriver;    // "390.157", or "" without the proprietary driver
    bool root = false;
    CpuInfo cpu;
    MemoryInfo memory;
    std::vector<PciDevice> gpus;
    std::vector<DiskInfo> disks;
};

SystemInfo detectSystem();

}  // namespace hwbl
