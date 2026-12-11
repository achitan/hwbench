#include "hwb/gpu/gpu_theoretical.h"

#include <format>

#include "hwb/specs/theoretical.h"

namespace hwb {
namespace {

const PciDevice* matchPciDevice(const std::vector<PciDevice>& devices, const GpuDeviceInfo& info) {
    const PciDevice* fallback = nullptr;
    for (const auto& d : devices) {
        if (d.vendorId != info.vendorId) continue;
        if (info.deviceId != 0 && d.deviceId != info.deviceId) continue;
        if (info.pciBus && d.busNumber) {
            if (*d.busNumber == *info.pciBus) return &d;
            continue;
        }
        if (!fallback) fallback = &d;
    }
    return fallback;
}

}  // namespace

std::string gpuLabel(const GpuDeviceInfo& info) { return std::format("{} [{}]", info.name, gpuApiName(info.api)); }

GpuTheoreticals resolveGpuTheoreticals(const Context& ctx, const GpuDeviceInfo& info) {
    GpuTheoreticals t;
    const GpuSpec* spec = ctx.specs.findGpu(info.name);

    if (info.integrated) {
        if (ctx.ramTheoretical) {
            t.hostLink = Theoretical{ctx.ramTheoretical->gbps, "shared system RAM: " + ctx.ramTheoretical->source};
            t.vram = t.hostLink;
        }
        t.linkNote = "integrated GPU: 'VRAM' is system RAM";
        return t;
    }

    if (const PciDevice* pci = matchPciDevice(ctx.system.displayDevices, info)) {
        auto link = queryPcieLink(pci->instanceId);  // fresh read: the link may have retrained since startup
        if (!link) link = pci->link;
        if (link) {
            t.hostLink = pcieTheoretical(*link);
            if (link->belowMax() && link->maxGen > 0)
                t.linkNote = std::format("link running below device max ({})", pcieLabel(link->maxGen, link->maxWidth));
        }
    }
    if (!t.hostLink && spec && spec->pcieGen && spec->pcieLanes)
        t.hostLink = Theoretical{pcieBandwidthGBps(*spec->pcieGen, *spec->pcieLanes),
                                 pcieLabel(*spec->pcieGen, *spec->pcieLanes) + " (spec DB)"};

    // Prefer the manufacturer-published figure; fall back to what the API reports.
    if (spec && spec->vramBandwidthGBps)
        t.vram = Theoretical{*spec->vramBandwidthGBps, "spec DB: " + spec->source};
    else if (info.vramFromApi)
        t.vram = info.vramFromApi;
    return t;
}

}  // namespace hwb
