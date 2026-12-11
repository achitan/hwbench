#pragma once

#include <memory>

#include "hwb/gpu/gpu_device.h"

namespace hwb {

// CUDA: NVIDIA GPUs only. Host memory is page-locked (pinned); timing uses CUDA events.
std::unique_ptr<IGpuBackend> createCudaBackend();

}  // namespace hwb
