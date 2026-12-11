#include "hwb/gpu/gpu_module.h"

#include <algorithm>
#include <format>

#include "hwb/core/log.h"
#include "hwb/core/units.h"
#include "hwb/gpu/backend_registry.h"
#include "hwb/gpu/gpu_theoretical.h"

namespace hwb {
namespace {

class GpuModule final : public IBenchmarkModule {
public:
    std::string_view name() const override { return "gpu"; }
    std::string_view description() const override {
        return "CPU <-> GPU transfers and GPU VRAM copy bandwidth (all GPUs, all APIs)";
    }

    void run(const Context& ctx, ResultSet& results) override {
        auto devices = enumerateAllGpuDevices(ctx.config.gpuApis);
        if (devices.empty()) {
            logWarn("No GPU could be opened through any compiled-in API");
            return;
        }
        for (auto& device : devices) {
            try {
                benchmarkDevice(ctx, *device, results);
            } catch (const std::exception& e) {
                logError(std::format("{}: {}", gpuLabel(device->info()), e.what()));
            }
        }
    }

private:
    static std::uint64_t transferBytes(const BenchConfig& cfg, const GpuDeviceInfo& info) {
        std::uint64_t bytes = cfg.gpuBufferBytes;
        if (!info.integrated && info.dedicatedVramBytes > 0)
            bytes = std::min<std::uint64_t>(bytes, info.dedicatedVramBytes / 4);  // D2D needs two buffers
        return std::max<std::uint64_t>(alignDown(bytes, 64 * KiB), 64 * KiB);
    }

    static Stats toStats(const std::vector<double>& seconds, double bytesPerCopy) {
        std::vector<double> gbps;
        for (double s : seconds) gbps.push_back(toGBps(bytesPerCopy, s));
        return Stats::fromSamples(std::move(gbps));
    }

    void benchmarkDevice(const Context& ctx, IGpuDevice& device, ResultSet& results) {
        const GpuDeviceInfo& info = device.info();
        const std::string label = gpuLabel(info);
        const std::uint64_t bytes = transferBytes(ctx.config, info);
        const int iterations = std::max(1, ctx.config.gpuIterations);
        logInfo(std::format("GPU: {} - {} MiB transfers, {} iterations", label, bytes / MiB, iterations));

        device.timeCopies(CopyDirection::HostToDevice, bytes, 2);  // warm-up: wakes the GPU and retrains the link
        const GpuTheoreticals theory = resolveGpuTheoreticals(ctx, info);
        const double b = static_cast<double>(bytes);

        Measurement h2d{"CPU -> GPU", "Host to device", label,
                        toStats(device.timeCopies(CopyDirection::HostToDevice, bytes, iterations), b), theory.hostLink,
                        theory.linkNote};
        publish(results, std::move(h2d));

        Measurement d2h{"GPU -> CPU", "Device to host", label,
                        toStats(device.timeCopies(CopyDirection::DeviceToHost, bytes, iterations), b), theory.hostLink,
                        theory.linkNote};
        publish(results, std::move(d2h));

        // A VRAM->VRAM copy reads and writes every byte, so it moves 2x the buffer size through the memory bus.
        device.timeCopies(CopyDirection::DeviceToDevice, bytes, 1);
        Measurement d2d{"GPU <-> VRAM", "Device copy (read+write)", label,
                        toStats(device.timeCopies(CopyDirection::DeviceToDevice, bytes, iterations), 2.0 * b),
                        theory.vram, info.integrated ? theory.linkNote : ""};
        publish(results, std::move(d2d));
    }
};

}  // namespace

std::unique_ptr<IBenchmarkModule> makeGpuModule() { return std::make_unique<GpuModule>(); }

}  // namespace hwb
