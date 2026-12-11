#include "devnode_util.h"

#include <initguid.h>  // must precede devpkey/pciprop so the property keys get defined here
#include <devpkey.h>
#include <pciprop.h>

#include <vector>

#include "hwb/core/strings.h"

namespace hwb::detail {

std::string deviceInstanceId(DEVINST devinst) {
    ULONG len = 0;
    if (CM_Get_Device_ID_Size(&len, devinst, 0) != CR_SUCCESS) return {};
    std::wstring buffer(len + 1, L'\0');
    if (CM_Get_Device_IDW(devinst, buffer.data(), len + 1, 0) != CR_SUCCESS) return {};
    buffer.resize(len);
    return toUtf8(buffer);
}

std::optional<std::uint32_t> devnodeUint32(DEVINST devinst, const DEVPROPKEY& key) {
    DEVPROPTYPE type = 0;
    std::uint32_t value = 0;
    ULONG size = sizeof(value);
    if (CM_Get_DevNode_PropertyW(devinst, &key, &type, reinterpret_cast<PBYTE>(&value), &size, 0) == CR_SUCCESS &&
        type == DEVPROP_TYPE_UINT32)
        return value;
    return std::nullopt;
}

std::optional<std::string> devnodeString(DEVINST devinst, const DEVPROPKEY& key) {
    DEVPROPTYPE type = 0;
    ULONG size = 0;
    if (CM_Get_DevNode_PropertyW(devinst, &key, &type, nullptr, &size, 0) != CR_BUFFER_SMALL || size == 0)
        return std::nullopt;
    std::vector<BYTE> buffer(size + sizeof(wchar_t), 0);
    if (CM_Get_DevNode_PropertyW(devinst, &key, &type, buffer.data(), &size, 0) != CR_SUCCESS) return std::nullopt;
    if (type != DEVPROP_TYPE_STRING && type != DEVPROP_TYPE_STRING_LIST) return std::nullopt;
    // For a string list, the first entry is returned.
    return toUtf8(reinterpret_cast<const wchar_t*>(buffer.data()));
}

std::optional<PcieLink> pcieLinkOf(DEVINST devinst, int maxAncestorDepth) {
    for (int depth = 0; depth <= maxAncestorDepth; ++depth) {
        auto speed = devnodeUint32(devinst, DEVPKEY_PciDevice_CurrentLinkSpeed);
        auto width = devnodeUint32(devinst, DEVPKEY_PciDevice_CurrentLinkWidth);
        auto maxSpeed = devnodeUint32(devinst, DEVPKEY_PciDevice_MaxLinkSpeed);
        auto maxWidth = devnodeUint32(devinst, DEVPKEY_PciDevice_MaxLinkWidth);
        if (speed || maxSpeed) {
            PcieLink link;
            // The link speed property uses the PCIe register encoding: 1 = 2.5 GT/s (Gen1) ... 5 = 32 GT/s (Gen5).
            link.currentGen = static_cast<int>(speed.value_or(0));
            link.currentWidth = static_cast<int>(width.value_or(0));
            link.maxGen = static_cast<int>(maxSpeed.value_or(0));
            link.maxWidth = static_cast<int>(maxWidth.value_or(0));
            return link;
        }
        DEVINST parent = 0;
        if (CM_Get_Parent(&parent, devinst, 0) != CR_SUCCESS) break;
        devinst = parent;
    }
    return std::nullopt;
}

}  // namespace hwb::detail
