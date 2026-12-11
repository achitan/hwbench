#include "hwb/sysinfo/storage_info.h"

#include "devnode_util.h"

#include <setupapi.h>
#include <winioctl.h>

#include <algorithm>
#include <map>
#include <vector>

#include "hwb/core/strings.h"

namespace hwb {
namespace {

// GUID_DEVINTERFACE_DISK, spelled out so no initguid tricks are needed in this TU.
constexpr GUID kDiskInterface = {0x53f56307, 0xb6bf, 0x11d0, {0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b}};

struct Handle {
    HANDLE h = INVALID_HANDLE_VALUE;
    explicit Handle(HANDLE handle) : h(handle) {}
    ~Handle() {
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    bool valid() const { return h != INVALID_HANDLE_VALUE; }
};

std::string busTypeName(STORAGE_BUS_TYPE type) {
    switch (type) {
        case BusTypeNvme: return "NVMe";
        case BusTypeSata: return "SATA";
        case BusTypeAta: return "ATA";
        case BusTypeUsb: return "USB";
        case BusTypeSas: return "SAS";
        case BusTypeScsi: return "SCSI";
        case BusTypeRAID: return "RAID";
        case BusTypeSd: return "SD";
        case BusTypeMmc: return "MMC";
        case BusTypeVirtual: return "Virtual";
        case BusTypeFileBackedVirtual: return "VHD";
        case BusTypeSpaces: return "Storage Spaces";
        default: return "Other";
    }
}

std::string descriptorString(const std::vector<BYTE>& buf, DWORD offset) {
    if (offset == 0 || offset >= buf.size()) return {};
    const char* s = reinterpret_cast<const char*>(buf.data() + offset);
    return trim(std::string(s, strnlen(s, buf.size() - offset)));
}

// Disk number -> mount points of the fixed volumes that live on it.
std::map<std::uint32_t, std::vector<std::wstring>> volumeMountPointsByDisk() {
    std::map<std::uint32_t, std::vector<std::wstring>> result;
    wchar_t volumeName[MAX_PATH] = {};
    HANDLE find = FindFirstVolumeW(volumeName, MAX_PATH);
    if (find == INVALID_HANDLE_VALUE) return result;
    do {
        std::vector<wchar_t> paths(4096, L'\0');
        DWORD returned = 0;
        if (!GetVolumePathNamesForVolumeNameW(volumeName, paths.data(), static_cast<DWORD>(paths.size()), &returned))
            continue;
        const std::wstring mountPoint = paths.data();
        if (mountPoint.empty() || GetDriveTypeW(mountPoint.c_str()) != DRIVE_FIXED) continue;

        std::wstring device = volumeName;
        if (!device.empty() && device.back() == L'\\') device.pop_back();
        Handle volume(CreateFileW(device.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0,
                                  nullptr));
        if (!volume.valid()) continue;

        std::vector<BYTE> extents(sizeof(VOLUME_DISK_EXTENTS) + 16 * sizeof(DISK_EXTENT));
        DWORD bytes = 0;
        if (!DeviceIoControl(volume.h, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, nullptr, 0, extents.data(),
                             static_cast<DWORD>(extents.size()), &bytes, nullptr))
            continue;
        const auto* vde = reinterpret_cast<const VOLUME_DISK_EXTENTS*>(extents.data());
        for (DWORD i = 0; i < vde->NumberOfDiskExtents; ++i) {
            auto& list = result[vde->Extents[i].DiskNumber];
            if (std::find(list.begin(), list.end(), mountPoint) == list.end()) list.push_back(mountPoint);
        }
    } while (FindNextVolumeW(find, volumeName, MAX_PATH));
    FindVolumeClose(find);
    return result;
}

}  // namespace

std::vector<DiskInfo> enumerateDisks() {
    std::vector<DiskInfo> disks;
    const auto mounts = volumeMountPointsByDisk();

    HDEVINFO set = SetupDiGetClassDevsW(&kDiskInterface, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return disks;

    SP_DEVICE_INTERFACE_DATA iface{};
    iface.cbSize = sizeof(iface);
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(set, nullptr, &kDiskInterface, i, &iface); ++i) {
        DWORD needed = 0;
        SetupDiGetDeviceInterfaceDetailW(set, &iface, nullptr, 0, &needed, nullptr);
        if (needed == 0) continue;
        std::vector<BYTE> detailBuf(needed);
        auto* detail = reinterpret_cast<PSP_DEVICE_INTERFACE_DETAIL_DATA_W>(detailBuf.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        SP_DEVINFO_DATA devInfo{};
        devInfo.cbSize = sizeof(devInfo);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &iface, detail, needed, nullptr, &devInfo)) continue;

        // Access 0: query-only handle, no administrator rights required.
        Handle disk(CreateFileW(detail->DevicePath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0,
                                nullptr));
        if (!disk.valid()) continue;

        DiskInfo info;
        DWORD bytes = 0;
        STORAGE_DEVICE_NUMBER number{};
        if (!DeviceIoControl(disk.h, IOCTL_STORAGE_GET_DEVICE_NUMBER, nullptr, 0, &number, sizeof(number), &bytes,
                             nullptr))
            continue;
        info.number = number.DeviceNumber;

        STORAGE_PROPERTY_QUERY query{};
        query.PropertyId = StorageDeviceProperty;
        query.QueryType = PropertyStandardQuery;
        std::vector<BYTE> descBuf(4096, 0);
        if (DeviceIoControl(disk.h, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), descBuf.data(),
                            static_cast<DWORD>(descBuf.size()), &bytes, nullptr)) {
            const auto* desc = reinterpret_cast<const STORAGE_DEVICE_DESCRIPTOR*>(descBuf.data());
            std::string vendor = descriptorString(descBuf, desc->VendorIdOffset);
            std::string product = descriptorString(descBuf, desc->ProductIdOffset);
            if (equalsIgnoreCase(vendor, "nvme") || containsIgnoreCase(product, vendor)) vendor.clear();
            info.model = trim(vendor.empty() ? product : vendor + " " + product);
            info.busType = busTypeName(desc->BusType);
        }

        query.PropertyId = StorageDeviceSeekPenaltyProperty;
        DEVICE_SEEK_PENALTY_DESCRIPTOR seek{};
        if (DeviceIoControl(disk.h, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), &seek, sizeof(seek), &bytes,
                            nullptr)) {
            info.seekPenaltyKnown = true;
            info.isSsd = !seek.IncursSeekPenalty;
        }

        DISK_GEOMETRY_EX geometry{};
        if (DeviceIoControl(disk.h, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, nullptr, 0, &geometry, sizeof(geometry), &bytes,
                            nullptr))
            info.sizeBytes = static_cast<std::uint64_t>(geometry.DiskSize.QuadPart);

        info.instanceId = detail::deviceInstanceId(devInfo.DevInst);
        if (info.busType == "NVMe") info.link = detail::pcieLinkOf(devInfo.DevInst, 4);
        if (auto it = mounts.find(info.number); it != mounts.end()) info.mountPoints = it->second;
        if (info.model.empty()) info.model = "Disk " + std::to_string(info.number);
        disks.push_back(std::move(info));
    }
    SetupDiDestroyDeviceInfoList(set);

    std::sort(disks.begin(), disks.end(), [](const DiskInfo& a, const DiskInfo& b) { return a.number < b.number; });
    return disks;
}

}  // namespace hwb
