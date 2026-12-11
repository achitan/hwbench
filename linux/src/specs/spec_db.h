#pragma once
// Manufacturer figures that hardware cannot report itself (config/specs.json).

#include <string>
#include <vector>

namespace hwbl {

struct CpuSpec {
    std::string match, source;
    double memoryBandwidthGBps = 0;  // published maximum memory bandwidth
    int memoryChannels = 0;
};

struct GpuSpec {
    std::string match, source;
    double vramGBps = 0;
    int pcieGen = 0, pcieLanes = 0;  // what the GPU supports (informational)
};

struct StorageSpec {
    std::string match, source;
    double readGBps = 0, writeGBps = 0;  // sequential
    double randomReadIops = 0;           // 4 KiB, datasheet queue depth
};

class SpecDb {
public:
    bool load(const std::string& path, std::string& error);
    const std::string& path() const { return path_; }

    // Longest case-insensitive "match" substring of name wins.
    const CpuSpec* findCpu(const std::string& name) const;
    const GpuSpec* findGpu(const std::string& name) const;
    const StorageSpec* findStorage(const std::string& name) const;

private:
    std::string path_;
    std::vector<CpuSpec> cpus_;
    std::vector<GpuSpec> gpus_;
    std::vector<StorageSpec> storage_;
};

}  // namespace hwbl
