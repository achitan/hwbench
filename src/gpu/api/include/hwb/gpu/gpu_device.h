#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "hwb/core/result.h"

namespace hwb {

enum class GpuApi { D3D12, CUDA, Vulkan };
std::string_view gpuApiName(GpuApi api);

enum class CopyDirection {
    HostToDevice,    // system RAM -> VRAM (over PCIe on discrete GPUs)
    DeviceToHost,    // VRAM -> system RAM
    DeviceToDevice,  // VRAM -> VRAM
};

struct GpuDeviceInfo {
    std::string name;
    GpuApi api = GpuApi::D3D12;
    std::uint32_t vendorId = 0;
    std::uint32_t deviceId = 0;               // 0 if the API does not expose it
    std::optional<std::uint32_t> pciBus;      // used to match the PCI device when available
    bool integrated = false;                  // shares system memory with the CPU
    std::uint64_t dedicatedVramBytes = 0;
    std::optional<Theoretical> vramFromApi;   // VRAM bandwidth derived from API-reported clocks/bus width
};

// One GPU as seen through one API. Implementations must be usable from a single thread.
class IGpuDevice {
public:
    virtual ~IGpuDevice() = default;
    virtual const GpuDeviceInfo& info() const = 0;

    // Executes `iterations` copies of `bytes` and returns the GPU-timed duration of each copy in seconds.
    // Host memory is pinned / upload-heap / host-visible memory as appropriate for the API.
    virtual std::vector<double> timeCopies(CopyDirection direction, std::uint64_t bytes, int iterations) = 0;

    // Streaming upload interface, used by the SSD -> RAM -> GPU pipeline.
    // Staging slots are host-writable, 4 KiB aligned (suitable for unbuffered file I/O).
    virtual void createStaging(std::uint64_t chunkBytes, int slots) = 0;
    virtual std::byte* stagingPointer(int slot) = 0;
    virtual void submitUpload(int slot, std::uint64_t bytes) = 0;  // asynchronous staging[slot] -> VRAM
    virtual void waitUpload(int slot) = 0;                          // no-op if nothing is pending
    virtual void destroyStaging() = 0;
};

class IGpuBackend {
public:
    virtual ~IGpuBackend() = default;
    virtual GpuApi api() const = 0;
    // Throws std::runtime_error if the API runtime is unavailable.
    virtual std::vector<std::unique_ptr<IGpuDevice>> enumerate() = 0;
};

}  // namespace hwb
