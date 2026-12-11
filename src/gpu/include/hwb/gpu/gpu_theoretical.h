#pragma once

#include <optional>
#include <string>

#include "hwb/framework/module.h"
#include "hwb/gpu/gpu_device.h"

namespace hwb {

struct GpuTheoreticals {
    std::optional<Theoretical> hostLink;  // CPU <-> GPU per direction (PCIe link, or DRAM for integrated GPUs)
    std::optional<Theoretical> vram;      // VRAM bandwidth
    std::string linkNote;
};

// Call after the GPU has done some work: laptop GPUs train their PCIe link down when idle.
GpuTheoreticals resolveGpuTheoreticals(const Context& ctx, const GpuDeviceInfo& info);

std::string gpuLabel(const GpuDeviceInfo& info);  // "NVIDIA GeForce MX550 [CUDA]"

}  // namespace hwb
