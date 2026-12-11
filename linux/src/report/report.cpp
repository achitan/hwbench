#include "report.h"

#include "common/strings.h"

#include <algorithm>
#include <iostream>
#include <map>

namespace hwbl {

void printHeading(const std::string& title) {
    const std::string line = "=== " + title + " ";
    std::cout << '\n' << line << std::string(line.size() < 75 ? 75 - line.size() : 3, '=') << '\n';
}

void printSystemSummary(const SystemInfo& s, const SpecDb& specs, const std::optional<Theoretical>& ram) {
    printHeading("System");
    std::cout << "Host      " << s.hostName << " - " << s.osName << ", kernel " << s.kernel << (s.root ? " (root)" : "")
              << '\n';

    const CpuInfo& c = s.cpu;
    std::cout << "CPU       " << c.model << " (" << c.vendor << ")\n";
    std::cout << strf("          %d package(s), %d cores, %zu threads, %d NUMA node(s), Hyper-Threading: %s\n", c.packages,
                      c.cores, c.cpus.size(), c.nodes, c.hyperThreading() ? "yes" : "no");
    std::cout << "          ISA: " << c.isaLabel();
    if (c.maxMHz > 0) std::cout << strf(", max clock %.0f MHz", c.maxMHz);
    if (!c.governor.empty()) std::cout << ", governor " << c.governor << " (" << c.frequencyDriver << ")";
    std::cout << '\n';
    std::string caches;
    for (int l = 1; l <= 3; ++l)
        if (c.cacheSize(l))
            caches += strf("%sL%d %s%s", caches.empty() ? "" : ", ", l, formatBytes(static_cast<double>(c.cacheSize(l))).c_str(),
                           c.cacheSharedBy(l) > 2 ? " shared" : "");
    if (!caches.empty()) std::cout << "          caches: " << caches << '\n';
    if (const CpuSpec* spec = specs.findCpu(c.model))
        std::cout << strf("          published max memory bandwidth: %.1f GB/s, %d channels (%s)\n", spec->memoryBandwidthGBps,
                          spec->memoryChannels, spec->source.c_str());

    const MemoryInfo& m = s.memory;
    std::cout << "Memory    " << formatBytes(static_cast<double>(m.totalBytes)) << " total";
    if (!m.transparentHugePages.empty()) std::cout << ", transparent huge pages: " << m.transparentHugePages;
    std::cout << '\n';
    if (!m.smbiosReadable) {
        std::cout << "          module details need root (SMBIOS): run with sudo for the DIMM speed\n";
    } else {
        for (const auto& mod : m.modules)
            std::cout << strf("          %-14s %s %s %s %s @ %u MT/s (rated %u), %u-bit\n", mod.locator.c_str(),
                              mod.manufacturer.c_str(), mod.partNumber.c_str(),
                              formatBytes(static_cast<double>(mod.sizeBytes)).c_str(), mod.typeName.c_str(),
                              mod.configuredMTs, mod.ratedMTs, mod.dataWidthBits);
    }
    if (ram) std::cout << strf("          theoretical: %.2f GB/s  [%s]\n", ram->value, ram->source.c_str());
    else std::cout << "          theoretical: unknown (add the CPU to specs.json or run with sudo)\n";

    std::cout << "GPUs      ";
    if (s.gpus.empty()) std::cout << "none found\n";
    for (std::size_t i = 0; i < s.gpus.size(); ++i) {
        const PciDevice& g = s.gpus[i];
        if (i) std::cout << "          ";
        std::cout << g.displayName() << " at " << g.address;
        if (g.current) std::cout << ", " << pcieLabel(*g.current);
        if (g.max && g.current && (g.max->gts != g.current->gts || g.max->width != g.current->width))
            std::cout << " (max " << pcieLabel(*g.max) << ")";
        if (g.integrated()) std::cout << ", integrated";
        std::cout << ", driver " << (g.driver.empty() ? "none" : g.driver) << '\n';
    }
    if (!s.nvidiaDriver.empty()) std::cout << "          NVIDIA driver " << s.nvidiaDriver << '\n';

    std::cout << "Disks     ";
    if (s.disks.empty()) std::cout << "none found\n";
    for (std::size_t i = 0; i < s.disks.size(); ++i) {
        const DiskInfo& d = s.disks[i];
        if (i) std::cout << "          ";
        std::cout << d.name << " " << d.model << " (" << d.kindLabel() << ", " << formatBytes(static_cast<double>(d.sizeBytes));
        const std::string link = d.linkLabel();
        if (!link.empty()) std::cout << ", " << link;
        std::cout << ")";
        std::string mounts;
        for (const auto& v : d.volumes) mounts += (mounts.empty() ? "" : " ") + v.mountPoint;
        if (!mounts.empty()) std::cout << " mounted at " << mounts;
        std::cout << '\n';
    }
}

void printResults(const ResultSet& results) {
    std::vector<std::string> categories;
    for (const auto& m : results.items)
        if (std::find(categories.begin(), categories.end(), m.category) == categories.end()) categories.push_back(m.category);

    for (const auto& cat : categories) {
        printHeading(cat);
        std::vector<const Measurement*> rows;
        for (const auto& m : results.items)
            if (m.category == cat) rows.push_back(&m);

        std::size_t testW = 4, devW = 6;
        for (const auto* m : rows) {
            testW = std::max(testW, m->test.size());
            devW = std::max(devW, m->device.size());
        }
        // Footnotes: identical texts share one number.
        std::vector<std::string> notes;
        auto ref = [&](const std::string& text) {
            auto it = std::find(notes.begin(), notes.end(), text);
            if (it == notes.end()) {
                notes.push_back(text);
                return notes.size();
            }
            return static_cast<std::size_t>(it - notes.begin()) + 1;
        };

        std::cout << padRight("Test", testW) << "  " << padRight("Device", devW) << "  " << padLeft("Best", 9) << "  "
                  << padLeft("Median", 9) << "  " << padRight("Unit", 4) << "  " << padLeft("Theory", 9) << "  "
                  << padLeft("Eff.", 5) << "  Ref\n";
        for (const auto* m : rows) {
            std::string refs;
            std::string theory = "n/a", eff = "";
            if (m->theoretical && m->theoretical->value > 0) {
                theory = formatValue(m->theoretical->value, m->unit);
                if (m->higherIsBetter) eff = strf("%.0f%%", 100.0 * m->stats.best / m->theoretical->value);
                refs += strf("[%zu]", ref("theoretical: " + m->theoretical->source));
            }
            if (!m->note.empty()) refs += strf("[%zu]", ref("note: " + m->note));
            std::cout << padRight(m->test, testW) << "  " << padRight(m->device, devW) << "  "
                      << padLeft(formatValue(m->stats.best, m->unit), 9) << "  "
                      << padLeft(formatValue(m->stats.median, m->unit), 9) << "  " << padRight(m->unit, 4) << "  "
                      << padLeft(theory, 9) << "  " << padLeft(eff, 5) << "  " << refs << '\n';
        }
        for (std::size_t i = 0; i < notes.size(); ++i) std::cout << strf("  [%zu] ", i + 1) << notes[i] << '\n';
    }
    std::cout << "\nGB/s = 10^9 bytes per second. 'Best' is the best iteration (highest, or lowest for latency);\n"
                 "'Eff.' = best / theoretical. us = microseconds, ns = nanoseconds.\n";
}

void printSystemLoad(const SystemLoad& load, std::size_t count) {
    printHeading("System load");
    std::cout << strf(
        "This benchmark was run on a working system, not an idle one. Measured over %.0f s just before\n"
        "the tests: CPU %.0f%% busy, RAM %s of %s in use, load average %.2f.\n"
        "The top %zu hardware consumers (hwbench excluded) were:\n",
        load.sampleSeconds, load.totalCpuPercent, formatBytes(static_cast<double>(load.memoryInUseBytes)).c_str(),
        formatBytes(static_cast<double>(load.memoryTotalBytes)).c_str(), load.loadAverage1, count);

    auto appLabel = [](const AppUsage& a) {
        return a.processes > 1 ? strf("%s (%d processes)", a.name.c_str(), a.processes) : a.name;
    };
    // Prints the `count` largest apps by `key`; apps below `minimum` are left out.
    auto top = [&](const std::string& title, double minimum, auto key, auto describe) {
        std::vector<const AppUsage*> apps;
        for (const auto& a : load.apps)
            if (key(a) >= minimum) apps.push_back(&a);
        std::sort(apps.begin(), apps.end(), [&](const AppUsage* x, const AppUsage* y) { return key(*x) > key(*y); });
        if (apps.size() > count) apps.resize(count);
        std::cout << '\n' << title << '\n';
        if (apps.empty()) std::cout << "  (no measurable use)\n";
        std::size_t width = 0;
        for (const auto* a : apps) width = std::max(width, appLabel(*a).size());
        for (std::size_t i = 0; i < apps.size(); ++i)
            std::cout << strf("  %zu. ", i + 1) << padRight(appLabel(*apps[i]), width) << "  " << describe(*apps[i]) << '\n';
    };

    top("RAM (resident anonymous memory)", 1024.0 * 1024.0,
        [](const AppUsage& a) { return static_cast<double>(a.memoryBytes); },
        [](const AppUsage& a) { return padLeft(formatBytes(static_cast<double>(a.memoryBytes)), 9); });
    top("CPU (share of all logical CPUs)", 0.05, [](const AppUsage& a) { return a.cpuPercent; },
        [](const AppUsage& a) { return padLeft(strf("%.1f%%", a.cpuPercent), 6); });

    std::string gpuTitle = load.nvmlAvailable ? "GPU (GPU memory, from NVML)" : "GPU (apps with a GPU device open, by RAM)";
    if (load.gpuUtilizationPercent >= 0) gpuTitle += strf(", whole GPU %.0f%% busy", load.gpuUtilizationPercent);
    if (load.nvmlAvailable) {
        top(gpuTitle, 1.0, [](const AppUsage& a) { return static_cast<double>(a.gpuMemoryBytes); },
            [](const AppUsage& a) { return padLeft(formatBytes(static_cast<double>(a.gpuMemoryBytes)), 9); });
    } else {
        top(gpuTitle, 1.0, [](const AppUsage& a) { return a.usesGpu ? static_cast<double>(a.memoryBytes) + 1 : 0.0; },
            [](const AppUsage&) { return std::string("uses the GPU"); });
    }
    if (load.hiddenProcesses > 0)
        std::cout << strf("\n%d processes of other users could not be inspected for GPU use; run with sudo to include them.\n",
                          load.hiddenProcesses);
}

}  // namespace hwbl
