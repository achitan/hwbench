#include "pci_info.h"

#include "common/strings.h"

#include <cstdlib>
#include <fstream>

namespace hwbl {

namespace {

std::optional<PcieLink> readLink(const std::string& dir, const char* speedFile, const char* widthFile) {
    const std::string speed = readLine(dir + "/" + speedFile);  // "5 GT/s", "8.0 GT/s PCIe", "Unknown"
    long long width = 0;
    if (speed.empty() || !readInt(dir + "/" + widthFile, width)) return std::nullopt;
    const double gts = std::atof(speed.c_str());
    if (gts <= 0 || width <= 0 || width > 32) return std::nullopt;
    return PcieLink{gts, static_cast<int>(width)};
}

// Looks up names in the pci.ids database shipped with pciutils / hwdata.
void lookupNames(PciDevice& d) {
    static const char* paths[] = {"/usr/share/misc/pci.ids", "/usr/share/hwdata/pci.ids", "/usr/share/pci.ids"};
    for (const char* path : paths) {
        std::ifstream in(path);
        if (!in) continue;
        const std::string vendorKey = strf("%04x", d.vendor);
        const std::string deviceKey = strf("%04x", d.device);
        std::string line;
        bool inVendor = false;
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '#') continue;
            if (line[0] != '\t') {
                if (inVendor) break;  // next vendor: device not listed
                if (startsWith(line, vendorKey + "  ")) {
                    inVendor = true;
                    d.vendorName = trim(line.substr(6));
                }
            } else if (inVendor && line.size() > 1 && line[1] != '\t' && startsWith(line.substr(1), deviceKey + "  ")) {
                d.deviceName = trim(line.substr(7));
                break;
            }
        }
        return;
    }
}

}  // namespace

PciDevice readPciDevice(const std::string& sysPath) {
    PciDevice d;
    d.sysPath = sysPath;
    d.address = baseName(sysPath);
    long long v = 0;
    if (readInt(sysPath + "/vendor", v)) d.vendor = static_cast<std::uint16_t>(v);
    if (readInt(sysPath + "/device", v)) d.device = static_cast<std::uint16_t>(v);
    if (readInt(sysPath + "/class", v)) d.classCode = static_cast<std::uint32_t>(v);
    d.bootVga = readLine(sysPath + "/boot_vga") == "1";
    d.driver = baseName(realPath(sysPath + "/driver"));
    d.current = readLink(sysPath, "current_link_speed", "current_link_width");
    d.max = readLink(sysPath, "max_link_speed", "max_link_width");
    lookupNames(d);
    return d;
}

std::vector<PciDevice> listDisplayDevices() {
    std::vector<PciDevice> out;
    const std::string root = "/sys/bus/pci/devices/";
    for (const auto& addr : listDir(root)) {
        long long cls = 0;
        if (readInt(root + addr + "/class", cls) && ((cls >> 16) & 0xFF) == 0x03) out.push_back(readPciDevice(root + addr));
    }
    return out;
}

void PciDevice::refreshLink() { current = readLink(sysPath, "current_link_speed", "current_link_width"); }

bool PciDevice::integrated() const {
    // Integrated GPUs sit on bus 00 and report no (or a fake) link of their own.
    return address.find(":00:") != std::string::npos && !current;
}

std::string PciDevice::displayName() const {
    std::string vendorPart = pciVendorShortName(vendor);
    if (vendorPart.empty()) vendorPart = vendorName;
    std::string name = deviceName;
    // pci.ids style "GF116M [GeForce GTX 560M]" -> "GeForce GTX 560M (GF116M)"
    const auto open = name.find('['), close = name.rfind(']');
    if (open != std::string::npos && close != std::string::npos && close > open) {
        const std::string chip = trim(name.substr(0, open));
        name = name.substr(open + 1, close - open - 1);
        if (!chip.empty()) name += " (" + chip + ")";
    }
    if (name.empty()) name = "display device";
    std::string out = vendorPart.empty() ? name : vendorPart + " " + name;
    return out + strf(" [%04X:%04X]", vendor, device);
}

int pcieGeneration(double gts) {
    if (gts < 3) return 1;
    if (gts < 6) return 2;
    if (gts < 12) return 3;
    if (gts < 24) return 4;
    if (gts < 48) return 5;
    return 6;
}

double pcieGBps(const PcieLink& link) {
    // Gen 1/2 use 8b/10b encoding, gen 3+ 128b/130b.
    const double efficiency = pcieGeneration(link.gts) <= 2 ? 0.8 : 128.0 / 130.0;
    return link.gts * efficiency / 8.0 * link.width;
}

std::string pcieLabel(const PcieLink& link) { return strf("PCIe %d.0 x%d", pcieGeneration(link.gts), link.width); }

std::string pciVendorShortName(std::uint16_t vendor) {
    switch (vendor) {
        case 0x10DE: return "NVIDIA";
        case 0x1002: return "AMD";
        case 0x8086: return "Intel";
        case 0x1AF4: return "virtio";
        case 0x15AD: return "VMware";
        case 0x1414: return "Microsoft";
        default: return {};
    }
}

}  // namespace hwbl
