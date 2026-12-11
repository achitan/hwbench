#include "hwb/sysinfo/cpu_info.h"

#include <windows.h>
#include <intrin.h>
#include <immintrin.h>

#include <array>
#include <cstring>
#include <map>
#include <set>
#include <vector>

#include "hwb/core/strings.h"

namespace hwb {
namespace {

std::string cpuidVendor() {
    std::array<int, 4> r{};
    __cpuid(r.data(), 0);
    char vendor[13] = {};
    std::memcpy(vendor + 0, &r[1], 4);
    std::memcpy(vendor + 4, &r[3], 4);
    std::memcpy(vendor + 8, &r[2], 4);
    return vendor;
}

std::string cpuidBrand() {
    std::array<int, 4> r{};
    __cpuid(r.data(), static_cast<int>(0x80000000));
    if (static_cast<unsigned>(r[0]) < 0x80000004u) return {};
    char brand[49] = {};
    for (int i = 0; i < 3; ++i) {
        __cpuid(r.data(), static_cast<int>(0x80000002 + i));
        std::memcpy(brand + i * 16, r.data(), 16);
    }
    return trim(brand);
}

void detectSimd(CpuInfo& info) {
    std::array<int, 4> r{};
    __cpuid(r.data(), 0);
    const int maxLeaf = r[0];
    __cpuid(r.data(), 1);
    const bool osxsave = (r[2] >> 27) & 1;
    const bool avx = (r[2] >> 28) & 1;
    bool osAvx = false;
    bool osAvx512 = false;
    if (osxsave) {
        const unsigned long long xcr0 = _xgetbv(0);
        osAvx = (xcr0 & 0x6) == 0x6;
        osAvx512 = (xcr0 & 0xE6) == 0xE6;
    }
    if (maxLeaf >= 7) {
        __cpuidex(r.data(), 7, 0);
        info.hasAvx2 = avx && osAvx && ((r[1] >> 5) & 1);
        info.hasAvx512f = osAvx512 && ((r[1] >> 16) & 1);
    }
}

template <class F>
void forEachProcessor(const GROUP_AFFINITY& affinity, F&& fn) {
    for (int bit = 0; bit < 64; ++bit)
        if (affinity.Mask & (KAFFINITY{1} << bit)) fn(affinity.Group, static_cast<std::uint8_t>(bit));
}

}  // namespace

CpuInfo collectCpuInfo() {
    CpuInfo info;
    info.vendor = cpuidVendor();
    info.brand = cpuidBrand();
    detectSimd(info);

    DWORD length = 0;
    GetLogicalProcessorInformationEx(RelationAll, nullptr, &length);
    std::vector<std::byte> buffer(length);
    auto* first = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data());
    if (length == 0 || !GetLogicalProcessorInformationEx(RelationAll, first, &length)) {
        SYSTEM_INFO si{};
        GetSystemInfo(&si);
        info.logicalProcessors = static_cast<int>(si.dwNumberOfProcessors);
        for (DWORD i = 0; i < si.dwNumberOfProcessors && i < 64; ++i)
            info.processors.push_back({0, static_cast<std::uint8_t>(i), 0, 0, static_cast<int>(i), 0});
        info.packages = info.numaNodes = 1;
        info.physicalCores = info.logicalProcessors;
        return info;
    }

    std::map<std::uint32_t, LogicalProcessor> byId;  // key = group << 8 | number
    auto at = [&](WORD group, std::uint8_t number) -> LogicalProcessor& {
        auto& lp = byId[(static_cast<std::uint32_t>(group) << 8) | number];
        lp.group = group;
        lp.number = number;
        return lp;
    };

    int coreIndex = 0;
    int packageIndex = 0;
    std::set<DWORD> numaNodes;
    std::set<BYTE> efficiencyClasses;

    for (DWORD offset = 0; offset < length;) {
        auto* e = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data() + offset);
        switch (e->Relationship) {
            case RelationProcessorCore: {
                const int core = coreIndex++;
                efficiencyClasses.insert(e->Processor.EfficiencyClass);
                for (WORD g = 0; g < e->Processor.GroupCount; ++g)
                    forEachProcessor(e->Processor.GroupMask[g], [&](WORD group, std::uint8_t number) {
                        auto& lp = at(group, number);
                        lp.core = core;
                        lp.efficiencyClass = e->Processor.EfficiencyClass;
                    });
                break;
            }
            case RelationProcessorPackage: {
                const int package = packageIndex++;
                for (WORD g = 0; g < e->Processor.GroupCount; ++g)
                    forEachProcessor(e->Processor.GroupMask[g],
                                     [&](WORD group, std::uint8_t number) { at(group, number).package = package; });
                break;
            }
            case RelationNumaNode: {
                const DWORD node = e->NumaNode.NodeNumber;
                numaNodes.insert(node);
                const WORD count = e->NumaNode.GroupCount == 0 ? 1 : e->NumaNode.GroupCount;
                for (WORD g = 0; g < count; ++g)
                    forEachProcessor(e->NumaNode.GroupMasks[g], [&](WORD group, std::uint8_t number) {
                        at(group, number).numaNode = static_cast<int>(node);
                    });
                break;
            }
            case RelationCache:
                if (e->Cache.Level == 3) info.l3Bytes += e->Cache.CacheSize;
                break;
            default: break;
        }
        offset += e->Size;
    }

    for (auto& [key, lp] : byId) info.processors.push_back(lp);
    info.logicalProcessors = static_cast<int>(info.processors.size());
    info.physicalCores = coreIndex;
    info.packages = packageIndex;
    info.numaNodes = static_cast<int>(numaNodes.size());
    info.hybrid = efficiencyClasses.size() > 1;
    return info;
}

}  // namespace hwb
