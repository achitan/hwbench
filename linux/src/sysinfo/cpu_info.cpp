#include "cpu_info.h"

#include "common/strings.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <sched.h>
#include <set>
#include <sstream>

namespace hwbl {

namespace {

const std::string kCpuRoot = "/sys/devices/system/cpu/";

std::uint64_t parseCacheSize(const std::string& s) {  // "32K", "6144K", "8M"
    char* end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    std::uint64_t mult = 1;
    if (end && (*end == 'K' || *end == 'k')) mult = 1024;
    if (end && (*end == 'M' || *end == 'm')) mult = 1024 * 1024;
    if (end && (*end == 'G' || *end == 'g')) mult = 1024ull * 1024 * 1024;
    return static_cast<std::uint64_t>(v * static_cast<double>(mult));
}

void readCpuinfo(CpuInfo& info) {
    std::istringstream in(readFile("/proc/cpuinfo"));
    std::string line, flags;
    while (std::getline(in, line)) {
        const auto colon = line.find(':');
        if (colon == std::string::npos) continue;
        const std::string key = trim(line.substr(0, colon));
        const std::string value = trim(line.substr(colon + 1));
        if (key == "model name" && info.model.empty()) info.model = value;
        else if (key == "vendor_id" && info.vendor.empty()) info.vendor = value;
        else if (key == "flags" && flags.empty()) flags = value;
    }
    std::set<std::string> f;
    for (const auto& w : splitWhitespace(flags)) f.insert(w);
    info.sse2 = f.count("sse2") > 0;
    info.sse42 = f.count("sse4_2") > 0;
    info.avx = f.count("avx") > 0;
    info.avx2 = f.count("avx2") > 0;
    info.avx512 = f.count("avx512f") > 0;
    // Collapse the runs of spaces some older CPUs put in their brand string.
    std::string compact;
    for (char c : info.model)
        if (!(c == ' ' && !compact.empty() && compact.back() == ' ')) compact += c;
    info.model = compact;
}

}  // namespace

CpuInfo detectCpu() {
    CpuInfo info;
    readCpuinfo(info);

    cpu_set_t allowed;
    CPU_ZERO(&allowed);
    const bool haveMask = sched_getaffinity(0, sizeof(allowed), &allowed) == 0;

    std::map<int, int> nodeOf;
    for (const auto& name : listDir("/sys/devices/system/node")) {
        if (!startsWith(name, "node")) continue;
        const int node = std::atoi(name.c_str() + 4);
        for (int cpu : parseCpuList(readLine("/sys/devices/system/node/" + name + "/cpulist"))) nodeOf[cpu] = node;
    }

    std::vector<int> online = parseCpuList(readLine(kCpuRoot + "online"));
    if (online.empty())
        for (int i = 0; i < CPU_SETSIZE && i < 64; ++i)
            if (haveMask && CPU_ISSET(i, &allowed)) online.push_back(i);

    std::set<std::pair<int, int>> coreSet;
    std::set<int> packageSet, nodeSet;
    for (int id : online) {
        if (haveMask && !CPU_ISSET(id, &allowed)) continue;
        LogicalCpu c;
        c.id = id;
        long long v = 0;
        const std::string topo = kCpuRoot + "cpu" + std::to_string(id) + "/topology/";
        if (readInt(topo + "physical_package_id", v)) c.package = static_cast<int>(v);
        if (readInt(topo + "core_id", v)) c.core = static_cast<int>(v);
        else c.core = id;
        c.node = nodeOf.count(id) ? nodeOf[id] : 0;
        info.cpus.push_back(c);
        coreSet.insert({c.package, c.core});
        packageSet.insert(c.package);
        nodeSet.insert(c.node);
    }
    info.cores = static_cast<int>(coreSet.size());
    info.packages = static_cast<int>(packageSet.size());
    info.nodes = static_cast<int>(nodeSet.size());

    if (!info.cpus.empty()) {
        const std::string first = kCpuRoot + "cpu" + std::to_string(info.cpus.front().id) + "/";
        for (const auto& idx : listDir(first + "cache")) {
            if (!startsWith(idx, "index")) continue;
            const std::string dir = first + "cache/" + idx + "/";
            CacheLevel cache;
            long long level = 0;
            readInt(dir + "level", level);
            cache.level = static_cast<int>(level);
            cache.type = readLine(dir + "type");
            cache.sizeBytes = parseCacheSize(readLine(dir + "size"));
            cache.sharedBy = std::max<int>(1, static_cast<int>(parseCpuList(readLine(dir + "shared_cpu_list")).size()));
            if (cache.sizeBytes) info.caches.push_back(cache);
        }
        long long khz = 0;
        if (readInt(first + "cpufreq/cpuinfo_max_freq", khz)) info.maxMHz = static_cast<double>(khz) / 1000.0;
        info.governor = readLine(first + "cpufreq/scaling_governor");
        info.frequencyDriver = readLine(first + "cpufreq/scaling_driver");
    }
    return info;
}

std::vector<int> CpuInfo::onePerCore() const {
    std::vector<int> out;
    std::set<std::pair<int, int>> seen;
    for (const auto& c : cpus)
        if (seen.insert({c.package, c.core}).second) out.push_back(c.id);
    return out;
}

std::vector<int> CpuInfo::allLogical() const {
    std::vector<int> out;
    for (const auto& c : cpus) out.push_back(c.id);
    return out;
}

std::vector<int> CpuInfo::nodeCpus(int node) const {
    std::vector<int> out;
    for (const auto& c : cpus)
        if (c.node == node) out.push_back(c.id);
    return out;
}

std::uint64_t CpuInfo::cacheSize(int level) const {
    for (const auto& c : caches)
        if (c.level == level && c.type != "Instruction") return c.sizeBytes;
    return 0;
}

int CpuInfo::cacheSharedBy(int level) const {
    for (const auto& c : caches)
        if (c.level == level && c.type != "Instruction") return c.sharedBy;
    return 1;
}

std::string CpuInfo::isaLabel() const {
    std::string s = sse42 ? "SSE4.2" : sse2 ? "SSE2" : "x87";
    if (avx) s += ", AVX";
    if (avx2) s += ", AVX2";
    if (avx512) s += ", AVX-512";
    return s;
}

}  // namespace hwbl
