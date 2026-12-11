#pragma once

#include <memory>

#include "hwb/gpu/gpu_device.h"

namespace hwb {

// Vulkan: every GPU with a Vulkan driver. Prefers a dedicated transfer (DMA) queue.
std::unique_ptr<IGpuBackend> createVulkanBackend();

}  // namespace hwb
