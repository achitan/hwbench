#pragma once

#include "common/result.h"
#include "gpu/gpu_device.h"
#include "specs/spec_db.h"
#include "sysinfo/system_info.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace hwbl {

struct BenchConfig {
    std::size_t memBytes = 512 * MiB;  // CPU <-> RAM working set (raised to >= 8x L3)
    int memIters = 5;
    int cacheIters = 5;
    int latencyIters = 5;
    std::size_t gpuBytes = 64 * MiB;
    int gpuIters = 10;
    std::string storageDir;            // empty: every disk
    std::size_t storageBytes = 1 * GiB;
    std::size_t storageBlock = 1 * MiB;
    int storageQd = 4;
    int storageIters = 2;
    double randomSeconds = 3;
    std::size_t chunkBytes = 8 * MiB;  // disk -> GPU pipeline
};

struct Context {
    const SystemInfo& system;
    const SpecDb& specs;
    const BenchConfig& config;
    std::optional<Theoretical> ram;
    std::vector<std::unique_ptr<IGpuDevice>>& gpus;
};

class IBenchmarkModule {
public:
    virtual ~IBenchmarkModule() = default;
    virtual std::string name() const = 0;         // used by --modules
    virtual std::string description() const = 0;
    virtual void run(Context& ctx, ResultSet& results) = 0;
};

std::unique_ptr<IBenchmarkModule> createMemoryModule();
std::unique_ptr<IBenchmarkModule> createCacheModule();
std::unique_ptr<IBenchmarkModule> createLatencyModule();
std::unique_ptr<IBenchmarkModule> createGpuModule();
std::unique_ptr<IBenchmarkModule> createStorageModule();

// PCI device behind an API device: by bus address, else by vendor.
const PciDevice* matchPciDevice(const SystemInfo& system, const GpuDeviceInfo& info);
// "GeForce GTX 560M [CUDA]"
std::string gpuLabel(const GpuDeviceInfo& info);
// Host <-> device limit: the PCIe link, or system RAM for integrated GPUs.
std::optional<Theoretical> gpuLinkTheoretical(const Context& ctx, const PciDevice* pci);

}  // namespace hwbl
