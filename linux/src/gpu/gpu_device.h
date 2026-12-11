#pragma once
// GPU API abstraction. Every backend loads its driver library at runtime (dlopen),
// so the binary runs on machines without it and needs no SDK to build.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace hwbl {

enum class CopyKind { HostToDevice, DeviceToHost, DeviceToDevice };

struct GpuDeviceInfo {
    std::string api;          // "CUDA", "OpenGL"
    std::string name;         // as the API reports it
    std::string pciAddress;   // "0000:01:00.0", empty if the API cannot tell
    std::uint16_t pciVendor = 0;
    std::uint64_t vramBytes = 0;
    std::optional<double> vramGBpsFromDriver;  // e.g. CUDA memory clock x bus width
    std::string vramSourceFromDriver;
    std::string detail;       // driver / API version line for the report
    std::string hostMemory;   // what H2D/D2H copy from: "pinned", "GL client storage", ...
};

class IGpuDevice {
public:
    virtual ~IGpuDevice() = default;
    virtual const GpuDeviceInfo& info() const = 0;

    // Seconds per copy of `bytes`, one entry per measured iteration (after one warm-up).
    virtual std::vector<double> timeCopies(CopyKind kind, std::size_t bytes, int iterations, std::string& error) = 0;

    // Streaming upload used by the disk -> GPU pipeline. Slots are independent
    // host buffers (page aligned, usable with O_DIRECT) and device regions.
    virtual bool beginStream(std::size_t chunkBytes, int slots, std::string& error) = 0;
    virtual void* slotHostBuffer(int slot) = 0;
    virtual void uploadSlot(int slot, std::size_t bytes) = 0;  // may return before the copy ends
    virtual void waitSlot(int slot) = 0;                       // host buffer reusable afterwards
    virtual void endStream() = 0;                              // waits for everything, frees buffers
};

class IGpuBackend {
public:
    virtual ~IGpuBackend() = default;
    virtual std::string name() const = 0;
    // Devices this API can use; `error` explains an empty result.
    virtual std::vector<std::unique_ptr<IGpuDevice>> enumerate(std::string& error) = 0;
};

std::unique_ptr<IGpuBackend> createCudaBackend();
std::unique_ptr<IGpuBackend> createOpenGlBackend();

}  // namespace hwbl
