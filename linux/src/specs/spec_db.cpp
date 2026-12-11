#include "spec_db.h"

#include "common/json.h"
#include "common/strings.h"

namespace hwbl {

namespace {

template <typename T>
const T* findLongest(const std::vector<T>& list, const std::string& name) {
    const T* best = nullptr;
    for (const T& s : list)
        if (!s.match.empty() && containsNoCase(name, s.match) && (!best || s.match.size() > best->match.size())) best = &s;
    return best;
}

}  // namespace

bool SpecDb::load(const std::string& path, std::string& error) {
    path_ = path;
    const std::string text = readFile(path);
    if (text.empty()) {
        error = "cannot read " + path;
        return false;
    }
    try {
        const JsonValue root = JsonValue::parse(text);
        if (const JsonValue* list = root.find("cpus"))
            for (const auto& e : list->items())
                cpus_.push_back({e.stringAt("match"), e.stringAt("source"), e.numberAt("memory_bandwidth_gbps"),
                                 static_cast<int>(e.numberAt("memory_channels"))});
        if (const JsonValue* list = root.find("gpus"))
            for (const auto& e : list->items())
                gpus_.push_back({e.stringAt("match"), e.stringAt("source"), e.numberAt("vram_bandwidth_gbps"),
                                 static_cast<int>(e.numberAt("pcie_gen")), static_cast<int>(e.numberAt("pcie_lanes"))});
        if (const JsonValue* list = root.find("storage"))
            for (const auto& e : list->items())
                storage_.push_back({e.stringAt("match"), e.stringAt("source"), e.numberAt("read_mbps") / 1000.0,
                                    e.numberAt("write_mbps") / 1000.0, e.numberAt("random_read_iops")});
    } catch (const std::exception& ex) {
        error = path + ": " + ex.what();
        return false;
    }
    return true;
}

const CpuSpec* SpecDb::findCpu(const std::string& name) const { return findLongest(cpus_, name); }
const GpuSpec* SpecDb::findGpu(const std::string& name) const { return findLongest(gpus_, name); }
const StorageSpec* SpecDb::findStorage(const std::string& name) const { return findLongest(storage_, name); }

}  // namespace hwbl
