#include "hwb/gpu/gpu_device.h"

namespace hwb {

std::string_view gpuApiName(GpuApi api) {
    switch (api) {
        case GpuApi::D3D12: return "D3D12";
        case GpuApi::CUDA: return "CUDA";
        case GpuApi::Vulkan: return "Vulkan";
    }
    return "?";
}

}  // namespace hwb
