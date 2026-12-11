#pragma once

#include "pci_info.h"

#include <cstdint>
#include <optional>
#include <string>
#include <sys/types.h>
#include <vector>

namespace hwbl {

struct MountedVolume {
    std::string mountPoint;
    std::string fsType;
    dev_t device = 0;      // st_dev of files on this filesystem
    bool readOnly = false;
};

struct DiskInfo {
    std::string name;          // "sda", "nvme0n1"
    std::string model;
    std::string vendor;
    std::uint64_t sizeBytes = 0;
    bool rotational = false;   // HDD
    bool removable = false;
    std::string transport;     // "SATA", "NVMe", "USB", "virtio", "MMC", "SCSI"
    std::optional<double> sataGbps;       // negotiated SATA link, Gb/s (1.5 / 3.0 / 6.0)
    std::optional<PcieLink> nvmeLink, nvmeMaxLink;
    unsigned logicalBlock = 512;
    std::vector<MountedVolume> volumes;   // filesystems on the disk or its partitions

    std::string kindLabel() const;   // "SATA SSD", "SATA HDD", "NVMe SSD"
    std::string linkLabel() const;   // "SATA 3.0 Gb/s", "PCIe 3.0 x4", ""
};

std::vector<DiskInfo> listDisks();

}  // namespace hwbl
