#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace hwbl {

struct PcieLink {
    double gts = 0;  // transfer rate per lane, GT/s
    int width = 0;   // lanes
};

struct PciDevice {
    std::string address;  // "0000:01:00.0"
    std::string sysPath;  // /sys/bus/pci/devices/<address>
    std::uint16_t vendor = 0, device = 0;
    std::uint32_t classCode = 0;
    std::string vendorName, deviceName;  // from pci.ids, may be empty
    std::string driver;                   // bound kernel driver, e.g. "nvidia"
    bool bootVga = false;
    std::optional<PcieLink> current, max;

    std::string displayName() const;  // "NVIDIA GeForce GTX 560M (GF116M) [10DE:1251]"
    bool integrated() const;          // GPU on the root bus without its own link
    void refreshLink();               // re-reads current_link_*; links slow down when idle
};

PciDevice readPciDevice(const std::string& sysPath);
std::vector<PciDevice> listDisplayDevices();

// Per-direction payload bandwidth of a link after line encoding, GB/s.
double pcieGBps(const PcieLink& link);
int pcieGeneration(double gts);
std::string pcieLabel(const PcieLink& link);  // "PCIe 2.0 x16"

std::string pciVendorShortName(std::uint16_t vendor);  // NVIDIA / AMD / Intel

}  // namespace hwbl
