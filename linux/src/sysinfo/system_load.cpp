#include "system_load.h"

#include "common/strings.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <dlfcn.h>
#include <map>
#include <sstream>
#include <thread>
#include <unistd.h>

namespace hwbl {

namespace {

struct ProcSample {
    unsigned long long ticks = 0;  // utime + stime
    unsigned long long start = 0;  // starttime, detects PID reuse
};

bool readProcStat(int pid, ProcSample& out, std::string* comm = nullptr) {
    const std::string stat = readFile("/proc/" + std::to_string(pid) + "/stat");
    const auto open = stat.find('('), close = stat.rfind(')');
    if (open == std::string::npos || close == std::string::npos) return false;
    if (comm) *comm = stat.substr(open + 1, close - open - 1);
    const auto f = splitWhitespace(stat.substr(close + 1));  // f[0] = state (field 3)
    if (f.size() < 20) return false;
    out.ticks = std::strtoull(f[11].c_str(), nullptr, 10) + std::strtoull(f[12].c_str(), nullptr, 10);
    out.start = std::strtoull(f[19].c_str(), nullptr, 10);
    return true;
}

std::vector<int> listPids() {
    std::vector<int> pids;
    for (const auto& e : listDir("/proc"))
        if (!e.empty() && std::all_of(e.begin(), e.end(), ::isdigit)) pids.push_back(std::atoi(e.c_str()));
    return pids;
}

struct CpuTotals {
    unsigned long long busy = 0, total = 0;
};

CpuTotals readCpuTotals() {
    std::istringstream in(readFile("/proc/stat"));
    std::string line;
    std::getline(in, line);  // "cpu  user nice system idle iowait irq softirq steal ..."
    const auto f = splitWhitespace(line);
    CpuTotals t;
    for (std::size_t i = 1; i < f.size() && i <= 8; ++i) {
        const unsigned long long v = std::strtoull(f[i].c_str(), nullptr, 10);
        t.total += v;
        if (i != 4 && i != 5) t.busy += v;  // idle and iowait are not busy
    }
    return t;
}

std::uint64_t statusKb(const std::string& status, const char* key) {
    const auto pos = status.find(key);
    if (pos == std::string::npos) return 0;
    return std::strtoull(status.c_str() + pos + std::char_traits<char>::length(key), nullptr, 10) * 1024;
}

std::string appName(int pid, const std::string& comm, bool& kernelThread) {
    const std::string base = "/proc/" + std::to_string(pid);
    const std::string cmdline = readFile(base + "/cmdline");
    kernelThread = cmdline.empty();
    if (kernelThread) return "[kernel]";
    // comm is cut to 15 characters; argv[0] (or the script in argv[1]) has the full name.
    if (comm.size() >= 15) {
        const auto args = split(cmdline, '\0');
        for (std::size_t i = 0; i < args.size() && i < 2; ++i) {
            const std::string name = baseName(args[i]);
            if (startsWith(name, comm)) return name;
        }
    }
    char buf[4096];
    const ssize_t n = ::readlink((base + "/exe").c_str(), buf, sizeof(buf) - 1);
    if (n > 0) {
        std::string exe(buf, static_cast<std::size_t>(n));
        const auto deleted = exe.find(" (deleted)");
        if (deleted != std::string::npos) exe.erase(deleted);
        return baseName(exe);
    }
    return comm;  // other user's process: comm is world-readable (15 characters)
}

// 1 = uses a GPU, 0 = no, -1 = cannot tell (fds of another user's process).
int usesGpu(int pid) {
    const std::string dir = "/proc/" + std::to_string(pid) + "/fd";
    const auto fds = listDir(dir);
    if (fds.empty() && ::access(dir.c_str(), R_OK) != 0) return -1;
    char buf[256];
    for (const auto& fd : fds) {
        const ssize_t n = ::readlink((dir + "/" + fd).c_str(), buf, sizeof(buf) - 1);
        if (n <= 0) continue;
        const std::string target(buf, static_cast<std::size_t>(n));
        if (startsWith(target, "/dev/dri/")) return 1;
        if (startsWith(target, "/dev/nvidia") && target.size() > 11 && std::isdigit(static_cast<unsigned char>(target[11])))
            return 1;
    }
    return 0;
}

// Optional NVML (libnvidia-ml.so.1, part of the NVIDIA driver).
class Nvml {
public:
    Nvml() {
        lib_ = ::dlopen("libnvidia-ml.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!lib_) return;
        init_ = reinterpret_cast<int (*)()>(sym("nvmlInit_v2", "nvmlInit"));
        shutdown_ = reinterpret_cast<int (*)()>(sym("nvmlShutdown"));
        count_ = reinterpret_cast<int (*)(unsigned*)>(sym("nvmlDeviceGetCount_v2", "nvmlDeviceGetCount"));
        handle_ = reinterpret_cast<int (*)(unsigned, void**)>(sym("nvmlDeviceGetHandleByIndex_v2", "nvmlDeviceGetHandleByIndex"));
        // Unversioned symbols keep the original 16-byte nvmlProcessInfo_t layout.
        compute_ = reinterpret_cast<ProcFn>(sym("nvmlDeviceGetComputeRunningProcesses"));
        graphics_ = reinterpret_cast<ProcFn>(sym("nvmlDeviceGetGraphicsRunningProcesses"));
        util_ = reinterpret_cast<int (*)(void*, Utilization*)>(sym("nvmlDeviceGetUtilizationRates"));
        ok_ = init_ && shutdown_ && count_ && handle_ && init_() == 0;
    }
    ~Nvml() {
        if (ok_) shutdown_();
        if (lib_) ::dlclose(lib_);
    }
    bool ok() const { return ok_; }

    // pid -> bytes of GPU memory, summed over all GPUs. Returns false if no GPU reports it.
    bool processMemory(std::map<int, std::uint64_t>& out) {
        unsigned n = 0;
        if (!ok_ || count_(&n) != 0) return false;
        bool any = false;
        for (unsigned i = 0; i < n; ++i) {
            void* dev = nullptr;
            if (handle_(i, &dev) != 0) continue;
            for (ProcFn fn : {compute_, graphics_}) {
                if (!fn) continue;
                ProcessInfo infos[256];
                unsigned count = 256;
                if (fn(dev, &count, infos) != 0) continue;
                any = true;
                for (unsigned k = 0; k < count && k < 256; ++k)
                    if (infos[k].usedGpuMemory != ~0ull) out[static_cast<int>(infos[k].pid)] += infos[k].usedGpuMemory;
            }
        }
        return any;
    }

    double utilization() {
        unsigned n = 0;
        if (!ok_ || !util_ || count_(&n) != 0) return -1;
        double best = -1;
        for (unsigned i = 0; i < n; ++i) {
            void* dev = nullptr;
            Utilization u{};
            if (handle_(i, &dev) == 0 && util_(dev, &u) == 0) best = std::max(best, static_cast<double>(u.gpu));
        }
        return best;
    }

private:
    struct ProcessInfo {
        unsigned pid;
        unsigned long long usedGpuMemory;
    };
    struct Utilization {
        unsigned gpu, memory;
    };
    using ProcFn = int (*)(void*, unsigned*, ProcessInfo*);

    void* sym(const char* a, const char* b = nullptr) {
        void* p = ::dlsym(lib_, a);
        return p || !b ? p : ::dlsym(lib_, b);
    }

    void* lib_ = nullptr;
    bool ok_ = false;
    int (*init_)() = nullptr;
    int (*shutdown_)() = nullptr;
    int (*count_)(unsigned*) = nullptr;
    int (*handle_)(unsigned, void**) = nullptr;
    ProcFn compute_ = nullptr;
    ProcFn graphics_ = nullptr;
    int (*util_)(void*, Utilization*) = nullptr;
};

}  // namespace

SystemLoad sampleSystemLoad(double seconds, int excludePid) {
    SystemLoad load;
    load.sampleSeconds = seconds;

    std::map<int, ProcSample> before;
    for (int pid : listPids()) {
        ProcSample s;
        if (readProcStat(pid, s)) before[pid] = s;
    }
    const CpuTotals t0 = readCpuTotals();
    const auto start = std::chrono::steady_clock::now();
    std::this_thread::sleep_for(std::chrono::duration<double>(seconds));
    const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    const CpuTotals t1 = readCpuTotals();
    if (t1.total > t0.total)
        load.totalCpuPercent = 100.0 * static_cast<double>(t1.busy - t0.busy) / static_cast<double>(t1.total - t0.total);

    const long ticksPerSecond = ::sysconf(_SC_CLK_TCK);
    const long cpus = std::max(1L, ::sysconf(_SC_NPROCESSORS_ONLN));

    Nvml nvml;
    std::map<int, std::uint64_t> gpuMemory;
    load.nvmlAvailable = nvml.processMemory(gpuMemory);
    load.gpuUtilizationPercent = nvml.utilization();

    std::map<std::string, AppUsage> apps;
    for (int pid : listPids()) {
        if (pid == excludePid) continue;
        ProcSample now;
        std::string comm;
        if (!readProcStat(pid, now, &comm)) continue;
        bool kernelThread = false;
        const std::string name = appName(pid, comm, kernelThread);
        AppUsage& app = apps[name];
        app.name = name;
        ++app.processes;
        const auto it = before.find(pid);
        if (it != before.end() && it->second.start == now.start && now.ticks >= it->second.ticks)
            app.cpuPercent += 100.0 * static_cast<double>(now.ticks - it->second.ticks) /
                              (static_cast<double>(ticksPerSecond) * elapsed * static_cast<double>(cpus));
        if (kernelThread) continue;
        const std::string status = readFile("/proc/" + std::to_string(pid) + "/status");
        std::uint64_t mem = statusKb(status, "RssAnon:");
        if (!mem) mem = statusKb(status, "VmRSS:");
        app.memoryBytes += mem;
        const int gpu = usesGpu(pid);
        if (gpu == 1) app.usesGpu = true;
        if (gpu == -1) ++load.hiddenProcesses;
        const auto g = gpuMemory.find(pid);
        if (g != gpuMemory.end()) {
            app.usesGpu = true;
            app.gpuMemoryBytes += g->second;
        }
    }
    for (auto& kv : apps) load.apps.push_back(kv.second);

    std::istringstream in(readFile("/proc/meminfo"));
    std::string line;
    std::uint64_t total = 0, available = 0;
    while (std::getline(in, line)) {
        if (startsWith(line, "MemTotal:")) total = statusKb(line, "MemTotal:");
        if (startsWith(line, "MemAvailable:")) available = statusKb(line, "MemAvailable:");
    }
    load.memoryTotalBytes = total;
    load.memoryInUseBytes = total > available ? total - available : 0;
    load.loadAverage1 = std::atof(readLine("/proc/loadavg").c_str());
    return load;
}

}  // namespace hwbl
