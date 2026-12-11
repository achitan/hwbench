#pragma once

// Internal helpers around the Configuration Manager devnode property API.

#include <windows.h>
#include <cfgmgr32.h>
#include <devpropdef.h>

#include <cstdint>
#include <optional>
#include <string>

#include "hwb/sysinfo/pci_info.h"

namespace hwb::detail {

std::string deviceInstanceId(DEVINST devinst);
std::optional<std::uint32_t> devnodeUint32(DEVINST devinst, const DEVPROPKEY& key);
std::optional<std::string> devnodeString(DEVINST devinst, const DEVPROPKEY& key);

// PCIe link properties of this devnode, or of the nearest ancestor within maxDepth.
std::optional<PcieLink> pcieLinkOf(DEVINST devinst, int maxAncestorDepth);

}  // namespace hwb::detail
