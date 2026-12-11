#include "hwb/specs/spec_db.h"

#include <fstream>
#include <sstream>
#include <stdexcept>

#include "hwb/core/json.h"
#include "hwb/core/strings.h"

namespace hwb {
namespace {

std::optional<int> optInt(const JsonValue& v, std::string_view key) {
    if (auto n = v.getNumber(key)) return static_cast<int>(*n);
    return std::nullopt;
}

std::optional<double> optMBtoGB(const JsonValue& v, std::string_view key) {
    if (auto n = v.getNumber(key)) return *n / 1000.0;
    return std::nullopt;
}

template <class T>
const T* longestMatch(const std::vector<T>& entries, std::string_view name) {
    const T* best = nullptr;
    for (const auto& e : entries)
        if (!e.match.empty() && containsIgnoreCase(name, e.match) && (!best || e.match.size() > best->match.size()))
            best = &e;
    return best;
}

}  // namespace

bool SpecDb::load(const std::filesystem::path& path, std::string& error) {
    path_ = path;
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot open " + path.string();
        return false;
    }
    std::stringstream ss;
    ss << file.rdbuf();

    try {
        const JsonValue root = JsonValue::parse(ss.str());
        if (const JsonValue* cpus = root.find("cpus"); cpus && cpus->isArray())
            for (const auto& e : cpus->asArray())
                cpus_.push_back({e.getString("match").value_or(""), e.getNumber("max_memory_bandwidth_gbs"),
                                 optInt(e, "memory_channels"), e.getString("source").value_or("")});
        if (const JsonValue* gpus = root.find("gpus"); gpus && gpus->isArray())
            for (const auto& e : gpus->asArray())
                gpus_.push_back({e.getString("match").value_or(""), e.getNumber("vram_bandwidth_gbs"),
                                 optInt(e, "pcie_gen"), optInt(e, "pcie_lanes"), e.getString("source").value_or("")});
        if (const JsonValue* storage = root.find("storage"); storage && storage->isArray())
            for (const auto& e : storage->asArray())
                storage_.push_back({e.getString("match").value_or(""), optMBtoGB(e, "seq_read_mbs"),
                                    optMBtoGB(e, "seq_write_mbs"), e.getString("source").value_or("")});
    } catch (const std::exception& ex) {
        error = path.string() + ": " + ex.what();
        return false;
    }
    return true;
}

const CpuSpec* SpecDb::findCpu(std::string_view name) const { return longestMatch(cpus_, name); }
const GpuSpec* SpecDb::findGpu(std::string_view name) const { return longestMatch(gpus_, name); }
const StorageSpec* SpecDb::findStorage(std::string_view model) const { return longestMatch(storage_, model); }

}  // namespace hwb
