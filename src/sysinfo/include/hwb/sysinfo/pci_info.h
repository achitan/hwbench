#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace hwb {

struct PcieLink {
    int currentGen = 0;
    int currentWidth = 0;
    int maxGen = 0;
    int maxWidth = 0;

    bool hasCurrent() const { return currentGen > 0 && currentWidth > 0; }
    bool belowMax() const { return currentGen < maxGen || currentWidth < maxWidth; }
};

struct PciDevice {
    std::string instanceId;   // PnP device instance id, e.g. PCI\VEN_10DE&DEV_1F97&...
    std::string description;
    std::uint32_t vendorId = 0;
    std::uint32_t deviceId = 0;
    std::uint32_t subsysId = 0;
    std::optional<std::uint32_t> busNumber;
    std::optional<PcieLink> link;
};

// All present PCI display adapters (discrete and integrated GPUs).
std::vector<PciDevice> enumerateDisplayDevices();

// Re-reads the PCIe link of a device. When maxAncestorDepth > 0 and the device itself
// has no PCIe link properties, its parents are searched (used for disks -> NVMe controller).
std::optional<PcieLink> queryPcieLink(const std::string& instanceId, int maxAncestorDepth = 0);

// PCIe math. Bandwidth is per direction, after line encoding, in GB/s.
double pcieLaneRateGTs(int gen);
double pcieEncodingEfficiency(int gen);
double pcieBandwidthGBps(int gen, int width);
std::string pcieLabel(int gen, int width);  // "PCIe 4.0 x4"

std::string pciVendorName(std::uint32_t vendorId);

}  // namespace hwb
