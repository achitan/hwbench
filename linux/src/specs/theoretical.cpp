#include "theoretical.h"

#include "common/strings.h"

#include <algorithm>

namespace hwbl {

std::optional<Theoretical> ramTheoretical(const SystemInfo& system, const SpecDb& specs) {
    const CpuSpec* cpu = specs.findCpu(system.cpu.model);
    std::optional<Theoretical> fromModules;

    unsigned mts = 0, widthBits = 0;
    std::string type;
    for (const auto& m : system.memory.modules) {
        if (!m.effectiveMTs()) continue;
        mts = mts ? std::min(mts, m.effectiveMTs()) : m.effectiveMTs();  // all channels run at the slowest module
        widthBits += m.dataWidthBits ? m.dataWidthBits : 64;
        type = m.typeName;
    }
    if (mts && widthBits) {
        // Modules beyond the CPU's channel count share channels and add no bandwidth.
        if (cpu && cpu->memoryChannels > 0) widthBits = std::min<unsigned>(widthBits, 64u * static_cast<unsigned>(cpu->memoryChannels));
        fromModules = Theoretical{mts * 1e6 * widthBits / 8.0 / 1e9,
                                  strf("%s-%u x %u-bit bus (SMBIOS)", type.c_str(), mts, widthBits)};
    }

    if (cpu && cpu->memoryBandwidthGBps > 0) {
        Theoretical published{cpu->memoryBandwidthGBps, "CPU maximum, " + cpu->source + " (specs.json)"};
        if (!fromModules || fromModules->value > published.value) return published;
    }
    return fromModules;
}

std::optional<Theoretical> pcieTheoretical(const PciDevice& device) {
    if (!device.current) return std::nullopt;
    return Theoretical{pcieGBps(*device.current), pcieLabel(*device.current) + " negotiated link"};
}

std::optional<Theoretical> storageTheoretical(const DiskInfo& disk, const SpecDb& specs, DiskOp op) {
    const StorageSpec* spec = specs.findStorage(disk.vendor + " " + disk.model);
    if (spec) {
        const double v = op == DiskOp::SequentialRead ? spec->readGBps
                       : op == DiskOp::SequentialWrite ? spec->writeGBps
                                                         : spec->randomReadIops;
        if (v > 0) return Theoretical{v, spec->source + " (specs.json)"};
    }
    if (op == DiskOp::RandomRead) return std::nullopt;

    std::optional<Theoretical> link;
    if (disk.sataGbps) link = Theoretical{*disk.sataGbps * 0.8 / 8.0, strf("SATA %.1f Gb/s link (8b/10b)", *disk.sataGbps)};
    else if (disk.nvmeLink) link = Theoretical{pcieGBps(*disk.nvmeLink), pcieLabel(*disk.nvmeLink) + " link"};
    if (link && disk.rotational) link->source += "; HDD media is slower";
    return link;
}

}  // namespace hwbl
