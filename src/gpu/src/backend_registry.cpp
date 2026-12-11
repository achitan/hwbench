#include "hwb/gpu/backend_registry.h"

#include <algorithm>
#include <format>

#include "hwb/core/log.h"
#include "hwb/core/strings.h"

#if HWB_HAS_D3D12
#include "hwb/gpu/d3d12/d3d12_backend.h"
#endif
#if HWB_HAS_CUDA
#include "hwb/gpu/cuda/cuda_backend.h"
#endif
#if HWB_HAS_VULKAN
#include "hwb/gpu/vulkan/vulkan_backend.h"
#endif

namespace hwb {

std::vector<std::string_view> compiledGpuBackends() {
    std::vector<std::string_view> names;
#if HWB_HAS_D3D12
    names.push_back(gpuApiName(GpuApi::D3D12));
#endif
#if HWB_HAS_CUDA
    names.push_back(gpuApiName(GpuApi::CUDA));
#endif
#if HWB_HAS_VULKAN
    names.push_back(gpuApiName(GpuApi::Vulkan));
#endif
    return names;
}

std::vector<std::unique_ptr<IGpuBackend>> createGpuBackends(const std::vector<std::string>& apiFilter) {
    [[maybe_unused]] auto wanted = [&](GpuApi api) {
        return apiFilter.empty() || std::any_of(apiFilter.begin(), apiFilter.end(), [&](const std::string& f) {
                   return equalsIgnoreCase(f, gpuApiName(api));
               });
    };
    std::vector<std::unique_ptr<IGpuBackend>> backends;
#if HWB_HAS_D3D12
    if (wanted(GpuApi::D3D12)) backends.push_back(createD3D12Backend());
#endif
#if HWB_HAS_CUDA
    if (wanted(GpuApi::CUDA)) backends.push_back(createCudaBackend());
#endif
#if HWB_HAS_VULKAN
    if (wanted(GpuApi::Vulkan)) backends.push_back(createVulkanBackend());
#endif
    return backends;
}

std::vector<std::unique_ptr<IGpuDevice>> enumerateAllGpuDevices(const std::vector<std::string>& apiFilter) {
    std::vector<std::unique_ptr<IGpuDevice>> devices;
    for (auto& backend : createGpuBackends(apiFilter)) {
        try {
            auto found = backend->enumerate();
            if (found.empty()) logInfo(std::format("{}: no usable GPU found", gpuApiName(backend->api())));
            for (auto& d : found) devices.push_back(std::move(d));
        } catch (const std::exception& e) {
            logWarn(std::format("{} unavailable: {}", gpuApiName(backend->api()), e.what()));
        }
    }
    return devices;
}

}  // namespace hwb
