#include "storage_info.h"

#include "common/strings.h"

#include <cstdlib>
#include <map>
#include <sstream>
#include <sys/sysmacros.h>

namespace hwbl {

namespace {

const std::string kBlock = "/sys/block/";

bool skipDevice(const std::string& name) {
    static const char* prefixes[] = {"loop", "ram", "zram", "dm-", "sr", "md", "fd", "nbd", "zd"};
    for (const char* p : prefixes)
        if (startsWith(name, p)) return true;
    return name.find("boot") != std::string::npos || name.find("rpmb") != std::string::npos;
}

dev_t readDev(const std::string& path) {  // "8:1"
    const std::string s = readLine(path);
    const auto colon = s.find(':');
    if (colon == std::string::npos) return 0;
    return makedev(static_cast<unsigned>(std::atoi(s.c_str())), static_cast<unsigned>(std::atoi(s.c_str() + colon + 1)));
}

// Mount points use octal escapes for spaces and tabs ("\040").
std::string unescapeMount(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 3 < s.size()) {
            out += static_cast<char>(std::strtol(s.substr(i + 1, 3).c_str(), nullptr, 8));
            i += 3;
        } else {
            out += s[i];
        }
    }
    return out;
}

std::multimap<dev_t, MountedVolume> readMounts() {
    std::multimap<dev_t, MountedVolume> out;
    std::istringstream in(readFile("/proc/self/mountinfo"));
    std::string line;
    while (std::getline(in, line)) {
        // id parent major:minor root mountpoint options [optional...] - fstype source superoptions
        const auto fields = splitWhitespace(line);
        if (fields.size() < 7) continue;
        std::size_t dash = 6;
        while (dash < fields.size() && fields[dash] != "-") ++dash;
        if (dash + 1 >= fields.size()) continue;
        const auto colon = fields[2].find(':');
        if (colon == std::string::npos) continue;
        MountedVolume v;
        v.device = makedev(static_cast<unsigned>(std::atoi(fields[2].c_str())),
                           static_cast<unsigned>(std::atoi(fields[2].c_str() + colon + 1)));
        v.mountPoint = unescapeMount(fields[4]);
        v.fsType = fields[dash + 1];
        v.readOnly = ("," + fields[5] + ",").find(",ro,") != std::string::npos;
        out.emplace(v.device, v);
    }
    return out;
}

std::optional<double> sataLinkGbps(const std::string& devicePath) {
    // .../ata3/host2/target2:0:0/2:0:0:0 -> ata3 -> /sys/class/ata_link/link3/sata_spd
    const auto pos = devicePath.find("/ata");
    if (pos == std::string::npos) return std::nullopt;
    const auto end = devicePath.find('/', pos + 1);
    const std::string port = devicePath.substr(pos + 1, end == std::string::npos ? std::string::npos : end - pos - 1);
    for (const auto& link : listDir("/sys/class/ata_link")) {
        const std::string real = realPath("/sys/class/ata_link/" + link);
        if (real.find("/" + port + "/") == std::string::npos) continue;
        const std::string spd = readLine("/sys/class/ata_link/" + link + "/sata_spd");  // "3.0 Gb/s"
        const double v = std::atof(spd.c_str());
        if (v > 0) return v;
    }
    return std::nullopt;
}

}  // namespace

std::string DiskInfo::kindLabel() const {
    const std::string media = rotational ? "HDD" : "SSD";
    if (transport == "NVMe") return "NVMe SSD";
    if (transport == "MMC") return "eMMC/SD";
    if (transport.empty()) return media;
    return transport + " " + media;
}

std::string DiskInfo::linkLabel() const {
    if (sataGbps) return strf("SATA %.1f Gb/s", *sataGbps);
    if (nvmeLink) return pcieLabel(*nvmeLink);
    return {};
}

std::vector<DiskInfo> listDisks() {
    const auto mounts = readMounts();

    // dm-crypt / LVM volumes sit on partitions: map each dm device to the disks below it.
    std::multimap<std::string, dev_t> dmOnDisk;  // underlying block name -> dm dev
    for (const auto& name : listDir(kBlock)) {
        if (!startsWith(name, "dm-")) continue;
        const dev_t dm = readDev(kBlock + name + "/dev");
        for (const auto& slave : listDir(kBlock + name + "/slaves")) dmOnDisk.emplace(slave, dm);
    }

    std::vector<DiskInfo> disks;
    for (const auto& name : listDir(kBlock)) {
        if (skipDevice(name)) continue;
        const std::string dir = kBlock + name + "/";
        DiskInfo d;
        d.name = name;
        long long v = 0;
        if (readInt(dir + "size", v)) d.sizeBytes = static_cast<std::uint64_t>(v) * 512;
        if (d.sizeBytes == 0) continue;
        d.model = trim(readLine(dir + "device/model"));
        d.vendor = trim(readLine(dir + "device/vendor"));
        if (d.model.empty()) d.model = trim(readLine(dir + "device/name"));  // MMC
        d.rotational = readLine(dir + "queue/rotational") == "1";
        d.removable = readLine(dir + "removable") == "1";
        if (readInt(dir + "queue/logical_block_size", v) && v > 0) d.logicalBlock = static_cast<unsigned>(v);

        const std::string devPath = realPath(dir + "device");
        if (startsWith(name, "nvme")) {
            d.transport = "NVMe";
            const PciDevice pci = readPciDevice(realPath(dir + "device/device"));
            d.nvmeLink = pci.current;
            d.nvmeMaxLink = pci.max;
        } else if (devPath.find("/usb") != std::string::npos) {
            d.transport = "USB";
        } else if (devPath.find("/ata") != std::string::npos) {
            d.transport = "SATA";
            d.sataGbps = sataLinkGbps(devPath);
        } else if (startsWith(name, "vd") || devPath.find("virtio") != std::string::npos) {
            d.transport = "virtio";
        } else if (startsWith(name, "mmcblk")) {
            d.transport = "MMC";
        } else {
            d.transport = "SCSI";
        }

        // Filesystems on the whole disk, its partitions, and dm devices on top of either.
        std::vector<std::string> parts{name};
        for (const auto& sub : listDir(dir))
            if (startsWith(sub, name) && fileExists(dir + sub + "/partition")) parts.push_back(sub);
        std::vector<dev_t> devs;
        for (const auto& part : parts) {
            devs.push_back(readDev(kBlock + (part == name ? name : name + "/" + part) + "/dev"));
            auto range = dmOnDisk.equal_range(part);
            for (auto it = range.first; it != range.second; ++it) devs.push_back(it->second);
        }
        for (dev_t dev : devs) {
            auto range = mounts.equal_range(dev);
            for (auto it = range.first; it != range.second; ++it) d.volumes.push_back(it->second);
        }
        disks.push_back(d);
    }
    return disks;
}

}  // namespace hwbl
