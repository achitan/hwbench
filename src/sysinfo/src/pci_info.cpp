#include "hwb/sysinfo/pci_info.h"

#include "devnode_util.h"

#include <setupapi.h>
#include <initguid.h>
#include <devguid.h>
#include <devpkey.h>

#include <charconv>
#include <format>

#include "hwb/core/strings.h"

namespace hwb {
namespace {

std::uint32_t hexAfter(const std::string& id, std::string_view tag) {
    const auto pos = id.find(tag);
    if (pos == std::string::npos) return 0;
    std::uint32_t value = 0;
    const char* begin = id.data() + pos + tag.size();
    std::from_chars(begin, id.data() + id.size(), value, 16);
    return value;
}

}  // namespace

std::vector<PciDevice> enumerateDisplayDevices() {
    std::vector<PciDevice> devices;
    HDEVINFO set = SetupDiGetClassDevsW(&GUID_DEVCLASS_DISPLAY, nullptr, nullptr, DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE) return devices;

    SP_DEVINFO_DATA data{};
    data.cbSize = sizeof(data);
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &data); ++i) {
        PciDevice d;
        d.instanceId = detail::deviceInstanceId(data.DevInst);
        const std::string upper = toLower(d.instanceId);
        if (upper.rfind("pci\\", 0) != 0) continue;  // skip indirect/virtual display devices
        d.vendorId = hexAfter(upper, "ven_");
        d.deviceId = hexAfter(upper, "dev_");
        d.subsysId = hexAfter(upper, "subsys_");
        d.description = detail::devnodeString(data.DevInst, DEVPKEY_Device_DeviceDesc).value_or("Unknown display adapter");
        d.busNumber = detail::devnodeUint32(data.DevInst, DEVPKEY_Device_BusNumber);
        d.link = detail::pcieLinkOf(data.DevInst, 0);
        devices.push_back(std::move(d));
    }
    SetupDiDestroyDeviceInfoList(set);
    return devices;
}

std::optional<PcieLink> queryPcieLink(const std::string& instanceId, int maxAncestorDepth) {
    std::wstring wide = toWide(instanceId);
    DEVINST devinst = 0;
    if (CM_Locate_DevNodeW(&devinst, wide.data(), CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS) return std::nullopt;
    return detail::pcieLinkOf(devinst, maxAncestorDepth);
}

double pcieLaneRateGTs(int gen) {
    switch (gen) {
        case 1: return 2.5;
        case 2: return 5.0;
        case 3: return 8.0;
        case 4: return 16.0;
        case 5: return 32.0;
        case 6: return 64.0;
        default: return 0.0;
    }
}

double pcieEncodingEfficiency(int gen) {
    if (gen <= 0) return 0.0;
    if (gen <= 2) return 8.0 / 10.0;      // 8b/10b
    if (gen <= 5) return 128.0 / 130.0;   // 128b/130b
    return 242.0 / 256.0;                 // Gen6 FLIT mode (approximate payload efficiency)
}

double pcieBandwidthGBps(int gen, int width) {
    return pcieLaneRateGTs(gen) * pcieEncodingEfficiency(gen) * width / 8.0;
}

std::string pcieLabel(int gen, int width) {
    if (gen <= 0) return std::format("PCIe x{}", width);
    return std::format("PCIe {}.0 x{}", gen, width);
}

std::string pciVendorName(std::uint32_t vendorId) {
    switch (vendorId) {
        case 0x10DE: return "NVIDIA";
        case 0x1002:
        case 0x1022: return "AMD";
        case 0x8086: return "Intel";
        case 0x1414: return "Microsoft";
        case 0x5143: return "Qualcomm";
        default: return std::format("{:04X}", vendorId);
    }
}

}  // namespace hwb
