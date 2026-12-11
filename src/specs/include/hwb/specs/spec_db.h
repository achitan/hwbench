#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hwb {

// Manufacturer-published figures that cannot be read from the hardware itself.
// Entries are matched by case-insensitive substring of the device name; the longest match wins.

struct CpuSpec {
    std::string match;
    std::optional<double> maxMemoryBandwidthGBps;
    std::optional<int> memoryChannels;
    std::string source;
};

struct GpuSpec {
    std::string match;
    std::optional<double> vramBandwidthGBps;
    std::optional<int> pcieGen;
    std::optional<int> pcieLanes;
    std::string source;
};

struct StorageSpec {
    std::string match;
    std::optional<double> seqReadGBps;
    std::optional<double> seqWriteGBps;
    std::string source;
};

class SpecDb {
public:
    // Returns false and fills `error` when the file is missing or malformed.
    bool load(const std::filesystem::path& path, std::string& error);

    const CpuSpec* findCpu(std::string_view name) const;
    const GpuSpec* findGpu(std::string_view name) const;
    const StorageSpec* findStorage(std::string_view model) const;

    std::size_t size() const { return cpus_.size() + gpus_.size() + storage_.size(); }
    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
    std::vector<CpuSpec> cpus_;
    std::vector<GpuSpec> gpus_;
    std::vector<StorageSpec> storage_;
};

}  // namespace hwb
