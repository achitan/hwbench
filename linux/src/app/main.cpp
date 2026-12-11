// hwbench for Linux: entry point and module registry.

#include "options.h"

#include "bench/module.h"
#include "common/strings.h"
#include "report/report.h"
#include "specs/theoretical.h"
#include "sysinfo/system_load.h"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <memory>
#include <fstream>
#include <iostream>
#include <streambuf>
#include <sys/stat.h>
#include <unistd.h>

namespace {

// Copies everything written to std::cout into a file as well.
class TeeBuf final : public std::streambuf {
public:
    TeeBuf(std::streambuf* a, std::streambuf* b) : a_(a), b_(b) {}

protected:
    int overflow(int c) override {
        if (c == EOF) return !EOF;
        const int r1 = a_->sputc(static_cast<char>(c));
        const int r2 = b_->sputc(static_cast<char>(c));
        return r1 == EOF || r2 == EOF ? EOF : c;
    }
    std::streamsize xsputn(const char* s, std::streamsize n) override {
        a_->sputn(s, n);
        b_->sputn(s, n);
        return n;
    }
    int sync() override { return (a_->pubsync() | b_->pubsync()) == 0 ? 0 : -1; }

private:
    std::streambuf* a_;
    std::streambuf* b_;
};

std::string executableDir() {
    const std::string exe = hwbl::realPath("/proc/self/exe");
    const auto slash = exe.find_last_of('/');
    return slash == std::string::npos ? std::string(".") : exe.substr(0, slash);
}

bool makeDirs(const std::string& path) {
    std::string cur;
    for (const auto& part : hwbl::split(path, '/')) {
        cur += part + "/";
        if (!part.empty()) ::mkdir(cur.c_str(), 0755);
    }
    struct stat st {};
    return ::stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool wanted(const std::vector<std::string>& list, const std::string& name) {
    return list.empty() || std::find(list.begin(), list.end(), name) != list.end();
}

}  // namespace

int main(int argc, char** argv) {
    using namespace hwbl;
    Options options;
    std::string error;
    if (!parseOptions(argc, argv, options, error)) {
        std::cerr << "hwbench: " << error << "\nTry --help.\n";
        return 2;
    }
    if (options.help) {
        printUsage();
        return 0;
    }

    const std::string exeDir = executableDir();
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_r(&now, &local);
    char stamp[32];
    std::strftime(stamp, sizeof(stamp), "%Y-%m-%d_%H%M%S", &local);

    // The report file mirrors the console from here on.
    std::ofstream reportFile;
    std::string reportPath;
    std::streambuf* original = std::cout.rdbuf();
    std::unique_ptr<TeeBuf> tee;
    const SystemInfo system = detectSystem();
    if (!options.noReport && !options.listOnly) {
        std::string dir = options.reportDir;
        if (dir.empty() || dir[0] != '/') dir = exeDir + "/" + dir;
        if (makeDirs(dir)) {
            reportPath = dir + "/" + system.hostName + "_" + stamp + ".txt";
            reportFile.open(reportPath);
        }
        if (reportFile) {
            // Under sudo, hand the report back to the user who ran it.
            if (const char* uid = std::getenv("SUDO_UID")) {
                const char* gid = std::getenv("SUDO_GID");
                const auto u = static_cast<uid_t>(std::atoi(uid));
                const auto g = static_cast<gid_t>(gid ? std::atoi(gid) : 0);
                if (::chown(dir.c_str(), u, g) != 0 || ::chown(reportPath.c_str(), u, g) != 0) {}
            }
            tee = std::make_unique<TeeBuf>(original, reportFile.rdbuf());
            std::cout.rdbuf(tee.get());
        } else {
            std::cerr << "hwbench: cannot write a report in " << dir << " (use --report-dir or --no-report)\n";
            reportPath.clear();
        }
    }

    char started[64];
    std::strftime(started, sizeof(started), "%Y-%m-%d %H:%M:%S", &local);
    std::cout << "hwbench (Linux) " << HWBL_VERSION << "  -  " << started << '\n';

    SpecDb specs;
    const std::string specsPath = options.specsPath.empty() ? exeDir + "/specs.json" : options.specsPath;
    if (!specs.load(specsPath, error)) logWarn("spec database: " + error + " (theoretical values limited)");
    const auto ram = ramTheoretical(system, specs);
    printSystemSummary(system, specs, ram);

    // GPU devices are shared by the gpu and storage (disk -> GPU) modules.
    std::vector<std::unique_ptr<IGpuDevice>> gpus;
    const bool needGpus = options.listOnly || wanted(options.modules, "gpu") || wanted(options.modules, "storage");
    if (needGpus) {
        std::vector<std::unique_ptr<IGpuBackend>> backends;
        if (wanted(options.gpuApis, "cuda")) backends.push_back(createCudaBackend());
        if (wanted(options.gpuApis, "opengl")) backends.push_back(createOpenGlBackend());
        std::cout << "GPU APIs  ";
        bool first = true;
        for (auto& backend : backends) {
            std::string err;
            auto devices = backend->enumerate(err);
            if (!first) std::cout << "          ";
            first = false;
            std::cout << backend->name() << ": ";
            if (devices.empty()) std::cout << "not available - " << err << '\n';
            for (std::size_t i = 0; i < devices.size(); ++i) {
                const GpuDeviceInfo& info = devices[i]->info();
                if (i) std::cout << "          " << std::string(backend->name().size() + 2, ' ');
                std::cout << info.name << " (" << info.detail;
                if (info.vramBytes) std::cout << ", " << formatBytes(static_cast<double>(info.vramBytes));
                std::cout << ")\n";
            }
            for (auto& d : devices) gpus.push_back(std::move(d));
        }
    }
    if (options.listOnly) return 0;

    printHeading("Running tests");
    std::cout << "Sampling system load (2 s)...\n";
    const SystemLoad load = sampleSystemLoad(2.0, static_cast<int>(::getpid()));

    std::vector<std::unique_ptr<IBenchmarkModule>> modules;
    modules.push_back(createMemoryModule());
    modules.push_back(createCacheModule());
    modules.push_back(createLatencyModule());
    modules.push_back(createGpuModule());
    modules.push_back(createStorageModule());

    BenchConfig config = options.bench;
    Context ctx{system, specs, config, ram, gpus};
    ResultSet results;
    for (auto& m : modules) {
        if (!wanted(options.modules, m->name())) continue;
        std::cout << "\n-- " << m->name() << ": " << m->description() << '\n';
        m->run(ctx, results);
    }

    printResults(results);
    printSystemLoad(load);
    gpus.clear();
    if (!reportPath.empty()) std::cout << "\nReport saved to " << reportPath << '\n';
    std::cout.flush();
    std::cout.rdbuf(original);
    return 0;
}
