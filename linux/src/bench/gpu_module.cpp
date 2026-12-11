// CPU <-> GPU (host to device, device to host) and GPU <-> VRAM (device to device)
// for every device of every GPU API that works.

#include "module.h"

#include "common/strings.h"
#include "specs/theoretical.h"

#include <algorithm>

namespace hwbl {

const PciDevice* matchPciDevice(const SystemInfo& system, const GpuDeviceInfo& info) {
    if (!info.pciAddress.empty())
        for (const auto& d : system.gpus)
            if (toLower(d.address) == info.pciAddress) return &d;
    // By vendor: unique match, else the GPU that drives the console (boot VGA).
    const PciDevice* found = nullptr;
    int count = 0;
    for (const auto& d : system.gpus)
        if (d.vendor == info.pciVendor) {
            ++count;
            if (!found || d.bootVga) found = &d;
        }
    return count ? found : nullptr;
}

std::string gpuLabel(const GpuDeviceInfo& info) { return info.name + " [" + info.api + "]"; }

std::optional<Theoretical> gpuLinkTheoretical(const Context& ctx, const PciDevice* pci) {
    if (pci && pci->integrated()) {
        if (!ctx.ram) return std::nullopt;
        Theoretical t = *ctx.ram;
        t.source = "integrated GPU shares system RAM: " + t.source;
        return t;
    }
    return pci ? pcieTheoretical(*pci) : std::nullopt;
}

namespace {

class GpuModule final : public IBenchmarkModule {
public:
    std::string name() const override { return "gpu"; }
    std::string description() const override { return "CPU <-> GPU and GPU <-> VRAM transfers"; }

    void run(Context& ctx, ResultSet& results) override {
        if (ctx.gpus.empty()) {
            logWarn("no usable GPU API device; GPU tests skipped");
            return;
        }
        for (auto& dev : ctx.gpus) {
            const GpuDeviceInfo& info = dev->info();
            // Copy the PCI entry: its link is re-read after warm-up (idle GPUs slow their link down).
            std::optional<PciDevice> pci;
            if (const PciDevice* p = matchPciDevice(ctx.system, info)) pci = *p;

            std::size_t bytes = ctx.config.gpuBytes;
            if (info.vramBytes) bytes = std::min<std::size_t>(bytes, alignDown(info.vramBytes / 8, MiB));
            bytes = std::max<std::size_t>(bytes, MiB);

            const std::string label = gpuLabel(info);
            logInfo(strf("%s: %s transfers, %s", label.c_str(), formatBytes(static_cast<double>(bytes)).c_str(),
                         info.hostMemory.c_str()));

            struct Test {
                CopyKind kind;
                const char* category;
                const char* name;
            };
            const Test tests[] = {{CopyKind::HostToDevice, "CPU <-> GPU", "Host to device"},
                                  {CopyKind::DeviceToHost, "CPU <-> GPU", "Device to host"},
                                  {CopyKind::DeviceToDevice, "GPU <-> VRAM", "Device to device copy"}};
            for (const Test& t : tests) {
                std::string error;
                const auto seconds = dev->timeCopies(t.kind, bytes, ctx.config.gpuIters, error);
                if (seconds.empty()) {
                    logWarn(label + " " + t.name + ": " + (error.empty() ? "no result" : error));
                    continue;
                }
                // Device-to-device reads and writes every byte once.
                const double moved = static_cast<double>(bytes) * (t.kind == CopyKind::DeviceToDevice ? 2 : 1);
                std::vector<double> gbps;
                for (double s : seconds) gbps.push_back(toGBps(moved, s));

                Measurement m;
                m.category = t.category;
                m.test = t.name;
                m.device = label;
                m.stats = summarize(gbps);
                if (t.kind == CopyKind::DeviceToDevice) {
                    m.theoretical = vramTheoretical(ctx, info, pci ? &*pci : nullptr);
                    m.note = "counts bytes read + written";
                } else {
                    if (pci) pci->refreshLink();
                    m.theoretical = gpuLinkTheoretical(ctx, pci ? &*pci : nullptr);
                    if (pci && pci->current && pci->max &&
                        (pci->current->gts < pci->max->gts || pci->current->width < pci->max->width))
                        m.note = "link below device maximum (" + pcieLabel(*pci->max) + ")";
                    if (!info.hostMemory.empty() && info.hostMemory.find("pageable") != std::string::npos)
                        m.note += std::string(m.note.empty() ? "" : "; ") + "pageable memory, CPU-timed";
                }
                publish(results, m);
            }
        }
    }

private:
    static std::optional<Theoretical> vramTheoretical(const Context& ctx, const GpuDeviceInfo& info, const PciDevice* pci) {
        if (pci && pci->integrated()) return gpuLinkTheoretical(ctx, pci);
        const GpuSpec* spec = ctx.specs.findGpu(info.name);
        if (!spec && pci) spec = ctx.specs.findGpu(pci->displayName());
        if (spec && spec->vramGBps > 0) return Theoretical{spec->vramGBps, spec->source + " (specs.json)"};
        if (info.vramGBpsFromDriver) return Theoretical{*info.vramGBpsFromDriver, info.vramSourceFromDriver};
        return std::nullopt;
    }
};

}  // namespace

std::unique_ptr<IBenchmarkModule> createGpuModule() { return std::make_unique<GpuModule>(); }

}  // namespace hwbl
