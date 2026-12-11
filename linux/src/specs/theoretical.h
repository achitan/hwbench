#pragma once
// Theoretical maximums, derived from detected hardware and the spec database.

#include "common/result.h"
#include "spec_db.h"
#include "sysinfo/system_info.h"

#include <optional>

namespace hwbl {

// Memory speed x bus width (SMBIOS), capped by the CPU's published limit; else the published limit.
std::optional<Theoretical> ramTheoretical(const SystemInfo& system, const SpecDb& specs);

// Current negotiated PCIe link of a device, per direction.
std::optional<Theoretical> pcieTheoretical(const PciDevice& device);

enum class DiskOp { SequentialRead, SequentialWrite, RandomRead };

// Datasheet value from specs.json, else the interface limit (sequential only).
std::optional<Theoretical> storageTheoretical(const DiskInfo& disk, const SpecDb& specs, DiskOp op);

}  // namespace hwbl
