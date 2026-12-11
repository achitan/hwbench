// hwbench - modular hardware throughput benchmark.
//
// Data paths measured:
//   CPU <-> RAM          (memory module)
//   CPU -> GPU, GPU -> CPU, GPU <-> VRAM   (gpu module; D3D12 / CUDA / Vulkan)
//   SSD -> RAM, RAM -> SSD, SSD -> RAM -> GPU   (storage module)

#include <windows.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <iostream>
#include <memory>
#include <vector>

#include "hwb/core/log.h"
#include "hwb/core/strings.h"
#include "hwb/framework/module.h"
#include "hwb/gpu/backend_registry.h"
#include "hwb/gpu/gpu_module.h"
#include "hwb/memory/memory_module.h"
#include "hwb/report/console_report.h"
#include "hwb/specs/theoretical.h"
#include "hwb/storage/storage_module.h"
#include "hwb/sysinfo/system_info.h"
#include "options.h"
#include "report_file.h"

namespace {

std::filesystem::path executableDirectory() {
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (n < buffer.size()) {
            buffer.resize(n);
            break;
        }
        buffer.resize(buffer.size() * 2);
    }
    return std::filesystem::path(buffer).parent_path();
}

// Registry of benchmark modules. Add new modules here.
std::vector<std::unique_ptr<hwb::IBenchmarkModule>> createModules() {
    std::vector<std::unique_ptr<hwb::IBenchmarkModule>> modules;
    modules.push_back(hwb::makeMemoryModule());
    modules.push_back(hwb::makeGpuModule());
    modules.push_back(hwb::makeStorageModule());
    return modules;
}

// True when hwbench is the only process attached to its console, i.e. it was started by
// double-clicking the exe: Windows closes that console window as soon as we exit.
bool ownsConsoleWindow() {
    DWORD processes[2] = {};
    return GetConsoleProcessList(processes, 2) == 1;
}

}  // namespace

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);

    // Declared first so it runs last, after the report file is closed.
    struct KeepWindowOpen {
        ~KeepWindowOpen() {
            if (!ownsConsoleWindow()) return;
            std::cout << "\nPress Enter to close this window..." << std::flush;
            std::cin.get();
        }
    } keepWindowOpen;

    hwb::Options options;
    if (!hwb::parseOptions(argc, argv, options)) return 2;
    if (options.help) {
        hwb::printUsage();
        return 0;
    }

    const std::filesystem::path exeDir = executableDirectory();

    // Copy of all output, saved to results\ next to the exe by default (the portable kit keeps
    // every report on the USB drive). A hardware listing alone is not worth a report.
    std::unique_ptr<hwb::ReportFile> report;
    if (!options.noReport && !options.listOnly && !options.reportDir.empty()) {
        std::filesystem::path dir(options.reportDir);
        if (dir.is_relative()) dir = exeDir / dir;
        try {
            report = std::make_unique<hwb::ReportFile>(dir);
        } catch (const std::exception& e) {
            hwb::logWarn(std::string("Report not saved: ") + e.what());
        }
    }

    hwb::SpecDb specs;
    {
        const std::filesystem::path specsPath =
            options.specsPath.empty() ? exeDir / "specs.json" : std::filesystem::path(options.specsPath);
        std::string error;
        if (!specs.load(specsPath, error))
            hwb::logWarn("Spec database not loaded (" + error + "); only hardware-derived theoretical values available");
    }

    std::cout << "Collecting system information...\n";
    const hwb::SystemInfo system = hwb::collectSystemInfo();
    const auto ramTheoretical = hwb::computeRamTheoretical(system.memory, specs.findCpu(system.cpu.brand));
    hwb::printSystemSummary(system, specs, ramTheoretical);

    std::string backends;
    for (auto name : hwb::compiledGpuBackends()) backends += (backends.empty() ? "" : ", ") + std::string(name);
    std::cout << "GPU APIs  " << (backends.empty() ? "none compiled in" : backends) << "\n";

    if (options.listOnly) return 0;

    // What else is running: sampled before the tests so hwbench's own load does not mix in.
    std::cout << "\nSampling system load (2 s)...\n";
    const hwb::SystemLoad load = hwb::sampleSystemLoad(2.0, GetCurrentProcessId());

    // Steadier timings: keep background work from preempting the benchmark threads.
    SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);

    const hwb::Context context{system, specs, options.config, ramTheoretical};
    hwb::ResultSet results;
    for (auto& module : createModules()) {
        const bool selected =
            options.modules.empty() ||
            std::find(options.modules.begin(), options.modules.end(), std::string(module->name())) != options.modules.end();
        if (!selected) continue;

        std::cout << std::format("\n--- {}: {} ---\n", module->name(), module->description());
        try {
            module->run(context, results);
        } catch (const std::exception& e) {
            hwb::logError(std::format("module '{}' failed: {}", module->name(), e.what()));
        }
    }

    hwb::printResults(results);
    hwb::printSystemLoad(load);
    if (report) std::cout << "\nReport saved to " << report->path().string() << "\n";
    return 0;
}
