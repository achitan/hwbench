#pragma once

#include <memory>

#include "hwb/gpu/gpu_device.h"

namespace hwb {

// Direct3D 12: every hardware adapter (NVIDIA, AMD, Intel, ...). Transfers run on a
// COPY queue (the GPU's DMA engines) when it supports timestamps, otherwise on the DIRECT queue.
std::unique_ptr<IGpuBackend> createD3D12Backend();

}  // namespace hwb
