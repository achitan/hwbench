#pragma once

#include <optional>

#include "hwb/core/result.h"
#include "hwb/specs/spec_db.h"
#include "hwb/sysinfo/memory_info.h"
#include "hwb/sysinfo/pci_info.h"
#include "hwb/sysinfo/storage_info.h"

namespace hwb {

// Peak DRAM bandwidth = configured transfer rate x total populated bus width,
// capped by the CPU's published limit when the spec DB knows it.
std::optional<Theoretical> computeRamTheoretical(const MemoryInfo& memory, const CpuSpec* cpu);

// Per-direction bandwidth of the current negotiated PCIe link.
std::optional<Theoretical> pcieTheoretical(const PcieLink& link);

struct StorageTheoreticals {
    std::optional<Theoretical> read;
    std::optional<Theoretical> write;
};

// Spec DB sequential figures if known, otherwise the host interface limit (PCIe link / SATA III).
StorageTheoreticals computeStorageTheoretical(const DiskInfo* disk, const SpecDb& specs);

}  // namespace hwb
