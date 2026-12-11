#include "hwb/specs/theoretical.h"

#include <algorithm>
#include <format>

namespace hwb {

std::optional<Theoretical> computeRamTheoretical(const MemoryInfo& memory, const CpuSpec* cpu) {
    std::uint64_t widthBits = 0;
    std::uint32_t mts = 0;
    std::string type;
    for (const auto& m : memory.modules) {
        const std::uint32_t speed = m.configuredMTs ? m.configuredMTs : m.ratedMTs;
        if (!m.dataWidthBits || !speed) continue;
        widthBits += m.dataWidthBits;
        mts = mts ? std::min(mts, speed) : speed;  // the slowest module sets the pace
        type = m.typeName;
    }

    if (widthBits == 0) {
        if (cpu && cpu->maxMemoryBandwidthGBps)
            return Theoretical{*cpu->maxMemoryBandwidthGBps, "CPU max memory bandwidth (spec DB)"};
        return std::nullopt;
    }

    std::string capNote;
    if (cpu && cpu->memoryChannels && widthBits > static_cast<std::uint64_t>(*cpu->memoryChannels) * 64) {
        widthBits = static_cast<std::uint64_t>(*cpu->memoryChannels) * 64;
        capNote = ", capped to CPU channel count";
    }

    double gbps = static_cast<double>(mts) * 1e6 * (static_cast<double>(widthBits) / 8.0) / 1e9;
    std::string source = std::format("{}-{} x {}-bit bus (SMBIOS){}", type, mts, widthBits, capNote);
    if (cpu && cpu->maxMemoryBandwidthGBps && *cpu->maxMemoryBandwidthGBps < gbps) {
        gbps = *cpu->maxMemoryBandwidthGBps;
        source += ", capped by CPU spec";
    }
    return Theoretical{gbps, source};
}

std::optional<Theoretical> pcieTheoretical(const PcieLink& link) {
    if (!link.hasCurrent()) return std::nullopt;
    return Theoretical{pcieBandwidthGBps(link.currentGen, link.currentWidth),
                       pcieLabel(link.currentGen, link.currentWidth) + " negotiated link"};
}

StorageTheoreticals computeStorageTheoretical(const DiskInfo* disk, const SpecDb& specs) {
    StorageTheoreticals t;
    if (!disk) return t;

    std::optional<Theoretical> interfaceLimit;
    if (disk->link && disk->link->hasCurrent()) {
        interfaceLimit = pcieTheoretical(*disk->link);
        if (interfaceLimit) interfaceLimit->source += " (interface limit)";
    } else if (disk->busType == "SATA") {
        interfaceLimit = Theoretical{0.6, "SATA III 6 Gb/s (interface limit)"};
    }

    const StorageSpec* spec = specs.findStorage(disk->model);
    if (spec && spec->seqReadGBps)
        t.read = Theoretical{*spec->seqReadGBps, "spec DB: " + spec->source};
    else
        t.read = interfaceLimit;
    if (spec && spec->seqWriteGBps)
        t.write = Theoretical{*spec->seqWriteGBps, "spec DB: " + spec->source};
    else
        t.write = interfaceLimit;
    return t;
}

}  // namespace hwb
