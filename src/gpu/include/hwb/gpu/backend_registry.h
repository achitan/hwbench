#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "hwb/gpu/gpu_device.h"

namespace hwb {

// Backends compiled into this build, e.g. {"D3D12", "CUDA"}.
std::vector<std::string_view> compiledGpuBackends();

// Instantiates the compiled-in backends, optionally filtered by (case-insensitive) API name.
std::vector<std::unique_ptr<IGpuBackend>> createGpuBackends(const std::vector<std::string>& apiFilter);

// Enumerates every device of every selected backend; failures are logged, not thrown.
std::vector<std::unique_ptr<IGpuDevice>> enumerateAllGpuDevices(const std::vector<std::string>& apiFilter);

}  // namespace hwb
