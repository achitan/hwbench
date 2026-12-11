#include "hwb/sysinfo/system_load.h"

#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <psapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <charconv>
#include <map>
#include <string>
#include <vector>

#include "hwb/core/strings.h"

namespace hwb {
namespace {

std::uint64_t toUint64(const FILETIME& ft) {
    return (static_cast<std::uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
}

struct Handle {
    HANDLE h;
    explicit Handle(HANDLE handle) : h(handle) {}
    ~Handle() {
        if (h) CloseHandle(h);
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};

std::vector<DWORD> processIds() {
    std::vector<DWORD> pids(4096);
    DWORD bytes = 0;
    for (;;) {
        if (!EnumProcesses(pids.data(), static_cast<DWORD>(pids.size() * sizeof(DWORD)), &bytes)) return {};
        if (bytes < pids.size() * sizeof(DWORD)) break;
        pids.resize(pids.size() * 2);  // buffer was full: there may be more
    }
    pids.resize(bytes / sizeof(DWORD));
    return pids;
}

struct CpuSample {
    std::uint64_t creationTime = 0;  // guards against PID reuse between the two samples
    std::uint64_t busy100ns = 0;     // kernel + user time
};

std::map<DWORD, CpuSample> sampleProcessCpu() {
    std::map<DWORD, CpuSample> samples;
    for (DWORD pid : processIds()) {
        if (pid == 0) continue;  // System Idle Process
        Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
        if (!process.h) continue;
        FILETIME created{}, exited{}, kernel{}, user{};
        if (GetProcessTimes(process.h, &created, &exited, &kernel, &user))
            samples[pid] = {toUint64(created), toUint64(kernel) + toUint64(user)};
    }
    return samples;
}

std::uint64_t privateWorkingSet(DWORD pid) {
    Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
    if (!process.h) return 0;
    PROCESS_MEMORY_COUNTERS_EX2 ex2{};
    ex2.cb = sizeof(ex2);
    if (GetProcessMemoryInfo(process.h, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&ex2), sizeof(ex2)))
        return ex2.PrivateWorkingSetSize;
    PROCESS_MEMORY_COUNTERS basic{};  // older Windows 10 builds: no private working set
    basic.cb = sizeof(basic);
    return GetProcessMemoryInfo(process.h, &basic, sizeof(basic)) ? basic.WorkingSetSize : 0;
}

std::map<DWORD, std::string> processNames() {
    std::map<DWORD, std::string> names;
    Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (snapshot.h == INVALID_HANDLE_VALUE) {
        snapshot.h = nullptr;
        return names;
    }
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL ok = Process32FirstW(snapshot.h, &entry); ok; ok = Process32NextW(snapshot.h, &entry))
        names[entry.th32ProcessID] = toUtf8(entry.szExeFile);
    return names;
}

// "pid_1234_luid_0x00000000_0x0000D1E3_phys_0_eng_0_engtype_3D" -> 1234
DWORD pidFromInstance(std::wstring_view instance) {
    if (instance.rfind(L"pid_", 0) != 0) return 0;
    const std::string digits = toUtf8(instance.substr(4, instance.find(L'_', 4) - 4));
    DWORD pid = 0;
    std::from_chars(digits.data(), digits.data() + digits.size(), pid);
    return pid;
}

// Task Manager style per-process GPU usage from the "GPU Engine" and "GPU Process Memory"
// performance counters. English counter names are used, so this works on any Windows language.
class GpuCounters {
public:
    GpuCounters() {
        if (PdhOpenQueryW(nullptr, 0, &query_) != ERROR_SUCCESS) return;
        if (PdhAddEnglishCounterW(query_, L"\\GPU Engine(*)\\Utilization Percentage", 0, &utilization_) !=
                ERROR_SUCCESS ||
            PdhAddEnglishCounterW(query_, L"\\GPU Process Memory(*)\\Dedicated Usage", 0, &memory_) != ERROR_SUCCESS)
            return;
        ok_ = PdhCollectQueryData(query_) == ERROR_SUCCESS;  // first sample; rates need two
    }
    ~GpuCounters() {
        if (query_) PdhCloseQuery(query_);
    }
    GpuCounters(const GpuCounters&) = delete;
    GpuCounters& operator=(const GpuCounters&) = delete;

    bool ok() const { return ok_; }

    // Second sample. Returns per-PID {busiest engine %, dedicated bytes}.
    std::map<DWORD, std::pair<double, std::uint64_t>> collect() {
        std::map<DWORD, std::pair<double, std::uint64_t>> perPid;
        if (!ok_ || PdhCollectQueryData(query_) != ERROR_SUCCESS) {
            ok_ = false;
            return perPid;
        }
        // Utilization: sum engines of the same type on the same GPU, then take the busiest type.
        std::map<DWORD, std::map<std::wstring, double>> engines;
        forEachItem(utilization_, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, [&](std::wstring_view name, const PDH_FMT_COUNTERVALUE& v) {
            const DWORD pid = pidFromInstance(name);
            const auto luid = name.find(L"luid_");
            const auto type = name.find(L"engtype_");
            if (!pid || luid == std::wstring_view::npos || type == std::wstring_view::npos) return;
            const std::wstring key = std::wstring(name.substr(luid, name.find(L"_phys") - luid)) + L"|" +
                                     std::wstring(name.substr(type));
            engines[pid][key] += v.doubleValue;
        });
        for (auto& [pid, byType] : engines) {
            double busiest = 0.0;
            for (auto& [key, value] : byType) busiest = std::max(busiest, value);
            perPid[pid].first = std::min(busiest, 100.0);
        }
        forEachItem(memory_, PDH_FMT_LARGE, [&](std::wstring_view name, const PDH_FMT_COUNTERVALUE& v) {
            if (const DWORD pid = pidFromInstance(name); pid && v.largeValue > 0)
                perPid[pid].second += static_cast<std::uint64_t>(v.largeValue);
        });
        return perPid;
    }

private:
    template <class F>
    static void forEachItem(PDH_HCOUNTER counter, DWORD format, F&& fn) {
        DWORD bytes = 0, count = 0;
        if (PdhGetFormattedCounterArrayW(counter, format, &bytes, &count, nullptr) != static_cast<PDH_STATUS>(PDH_MORE_DATA))
            return;
        std::vector<BYTE> buffer(bytes);
        auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buffer.data());
        if (PdhGetFormattedCounterArrayW(counter, format, &bytes, &count, items) != ERROR_SUCCESS) return;
        for (DWORD i = 0; i < count; ++i) {
            const auto status = items[i].FmtValue.CStatus;
            if (status == PDH_CSTATUS_VALID_DATA || status == PDH_CSTATUS_NEW_DATA)
                fn(items[i].szName ? std::wstring_view(items[i].szName) : std::wstring_view{}, items[i].FmtValue);
        }
    }

    PDH_HQUERY query_ = nullptr;
    PDH_HCOUNTER utilization_ = nullptr;
    PDH_HCOUNTER memory_ = nullptr;
    bool ok_ = false;
};

struct SystemTimes {
    std::uint64_t idle = 0, total = 0;  // kernel time includes idle time
    static SystemTimes now() {
        FILETIME idle{}, kernel{}, user{};
        GetSystemTimes(&idle, &kernel, &user);
        return {toUint64(idle), toUint64(kernel) + toUint64(user)};
    }
};

}  // namespace

SystemLoad sampleSystemLoad(double seconds, std::uint32_t excludePid) {
    SystemLoad load;
    const DWORD cpus = std::max<DWORD>(1, GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));

    GpuCounters gpu;
    const auto cpuBefore = sampleProcessCpu();
    const SystemTimes sysBefore = SystemTimes::now();
    const ULONGLONG start = GetTickCount64();
    Sleep(static_cast<DWORD>(seconds * 1000.0));
    const auto cpuAfter = sampleProcessCpu();
    const SystemTimes sysAfter = SystemTimes::now();
    const auto gpuUsage = gpu.collect();
    load.gpuCountersAvailable = gpu.ok();
    load.sampleSeconds = static_cast<double>(GetTickCount64() - start) / 1000.0;

    const std::uint64_t sysTotal = sysAfter.total - sysBefore.total;
    const std::uint64_t sysIdle = sysAfter.idle - sysBefore.idle;
    if (sysTotal > 0) load.totalCpuPercent = 100.0 * static_cast<double>(sysTotal - sysIdle) / static_cast<double>(sysTotal);

    MEMORYSTATUSEX mem{};
    mem.dwLength = sizeof(mem);
    if (GlobalMemoryStatusEx(&mem)) {
        load.memoryTotalBytes = mem.ullTotalPhys;
        load.memoryInUseBytes = mem.ullTotalPhys - mem.ullAvailPhys;
    }

    // Aggregate per executable name.
    const double interval100ns = load.sampleSeconds * 1e7 * cpus;
    std::map<std::string, AppUsage> apps;  // key: lower-case name
    for (const auto& [pid, name] : processNames()) {
        if (pid == 0 || pid == excludePid) continue;
        AppUsage& app = apps[toLower(name)];
        if (app.name.empty()) app.name = name;
        ++app.processes;

        auto before = cpuBefore.find(pid);
        auto after = cpuAfter.find(pid);
        if (before != cpuBefore.end() && after != cpuAfter.end() &&
            before->second.creationTime == after->second.creationTime && interval100ns > 0)
            app.cpuPercent +=
                100.0 * static_cast<double>(after->second.busy100ns - before->second.busy100ns) / interval100ns;

        app.memoryBytes += privateWorkingSet(pid);
        if (auto g = gpuUsage.find(pid); g != gpuUsage.end()) {
            app.gpuPercent = std::min(100.0, app.gpuPercent + g->second.first);
            app.gpuMemoryBytes += g->second.second;
        }
    }
    for (auto& [key, app] : apps) load.apps.push_back(std::move(app));
    return load;
}

}  // namespace hwb
