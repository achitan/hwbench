#include "hwb/report/console_report.h"

#include <algorithm>
#include <format>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "hwb/core/strings.h"
#include "hwb/core/units.h"

namespace hwb {
namespace {

void heading(std::string_view title) {
    std::cout << '\n' << "=== " << title << " " << std::string(title.size() < 70 ? 70 - title.size() : 0, '=') << '\n';
}

std::string linkText(const std::optional<PcieLink>& link) {
    if (!link) return "no PCIe link info";
    std::string s = link->hasCurrent() ? pcieLabel(link->currentGen, link->currentWidth) : "link down/idle";
    if (link->maxGen > 0) s += std::format(" (device max {})", pcieLabel(link->maxGen, link->maxWidth));
    return s;
}

std::string pad(std::string s, std::size_t width) {
    if (s.size() < width) s.append(width - s.size(), ' ');
    return s;
}

std::string padLeft(std::string s, std::size_t width) {
    if (s.size() < width) s.insert(0, width - s.size(), ' ');
    return s;
}

}  // namespace

void printSystemSummary(const SystemInfo& sys, const SpecDb& specs, const std::optional<Theoretical>& ram) {
    heading("System");
    const auto& cpu = sys.cpu;
    std::cout << std::format("CPU       {} ({})\n", cpu.brand, cpu.vendor);
    std::cout << std::format("          {} package(s), {} cores, {} threads, {} NUMA node(s), hybrid: {}, AVX2: {}, "
                             "AVX-512: {}, L3: {}\n",
                             cpu.packages, cpu.physicalCores, cpu.logicalProcessors, cpu.numaNodes,
                             cpu.hybrid ? "yes" : "no", cpu.hasAvx2 ? "yes" : "no", cpu.hasAvx512f ? "yes" : "no",
                             formatBytes(cpu.l3Bytes));
    if (const CpuSpec* spec = specs.findCpu(cpu.brand); spec && spec->maxMemoryBandwidthGBps)
        std::cout << std::format("          published max memory bandwidth: {:.1f} GB/s ({})\n",
                                 *spec->maxMemoryBandwidthGBps, spec->source);

    std::cout << std::format("Memory    {} total, {} module(s)\n", formatBytes(sys.memory.totalPhysicalBytes),
                             sys.memory.modules.size());
    for (const auto& m : sys.memory.modules)
        std::cout << std::format("          {:<10} {} {} {} {} @ {} MT/s (rated {}), {}-bit\n", m.locator,
                                 m.manufacturer, m.partNumber, formatBytes(m.sizeBytes), m.typeName, m.configuredMTs,
                                 m.ratedMTs, m.dataWidthBits);
    if (ram)
        std::cout << std::format("          theoretical: {:.2f} GB/s  [{}]\n", ram->gbps, ram->source);
    else
        std::cout << "          theoretical: unknown (no SMBIOS memory data)\n";

    std::cout << "GPUs      ";
    if (sys.displayDevices.empty()) std::cout << "none found\n";
    for (std::size_t i = 0; i < sys.displayDevices.size(); ++i) {
        const auto& d = sys.displayDevices[i];
        std::cout << (i ? "          " : "")
                  << std::format("{} [{:04X}:{:04X}] {}\n", d.description, d.vendorId, d.deviceId, linkText(d.link));
    }

    std::cout << "Disks     ";
    if (sys.disks.empty()) std::cout << "none found\n";
    for (std::size_t i = 0; i < sys.disks.size(); ++i) {
        const auto& d = sys.disks[i];
        std::string mounts;
        for (const auto& mp : d.mountPoints) mounts += (mounts.empty() ? "" : ", ") + toUtf8(mp);
        std::cout << (i ? "          " : "")
                  << std::format("#{} {} ({} {}, {}){}{}\n", d.number, d.model, d.busType,
                                 d.seekPenaltyKnown ? (d.isSsd ? "SSD" : "HDD") : "?", formatBytes(d.sizeBytes),
                                 d.link ? ", " + linkText(d.link) : "",
                                 mounts.empty() ? ", no mounted volume" : ", volumes " + mounts);
    }
    std::cout << std::format("Spec DB   {} entries from {}\n", specs.size(),
                             specs.path().empty() ? "(none)" : specs.path().string());
}

void printResults(const ResultSet& results) {
    if (results.empty()) {
        heading("Results");
        std::cout << "No measurements were taken.\n";
        return;
    }

    // Keep categories in the order they were first produced.
    std::vector<std::string> categories;
    for (const auto& m : results)
        if (std::find(categories.begin(), categories.end(), m.category) == categories.end())
            categories.push_back(m.category);

    for (const auto& category : categories) {
        heading(category);
        std::size_t testW = 4, deviceW = 6;
        for (const auto& m : results)
            if (m.category == category) {
                testW = std::max(testW, m.test.size());
                deviceW = std::max(deviceW, m.device.size());
            }

        std::cout << pad("Test", testW) << "  " << pad("Device", deviceW) << "  " << padLeft("Best GB/s", 10) << "  "
                  << padLeft("Median", 8) << "  " << padLeft("Theory GB/s", 11) << "  " << padLeft("Eff.", 5)
                  << "  Ref\n";
        std::cout << std::string(testW + deviceW + 10 + 8 + 11 + 5 + 15, '-') << '\n';

        std::vector<std::string> footnotes;
        auto footnote = [&](const std::string& text) -> std::size_t {
            auto it = std::find(footnotes.begin(), footnotes.end(), text);
            if (it != footnotes.end()) return static_cast<std::size_t>(it - footnotes.begin()) + 1;
            footnotes.push_back(text);
            return footnotes.size();
        };

        for (const auto& m : results) {
            if (m.category != category) continue;
            std::string theory = "n/a", eff = "", ref;
            if (m.theoretical && m.theoretical->gbps > 0) {
                theory = std::format("{:.2f}", m.theoretical->gbps);
                eff = std::format("{:.0f}%", 100.0 * m.gbps.best / m.theoretical->gbps);
                ref = std::format("[{}]", footnote("theoretical: " + m.theoretical->source));
            }
            if (!m.note.empty()) ref += std::format("[{}]", footnote("note: " + m.note));
            std::cout << pad(m.test, testW) << "  " << pad(m.device, deviceW) << "  "
                      << padLeft(std::format("{:.2f}", m.gbps.best), 10) << "  "
                      << padLeft(std::format("{:.2f}", m.gbps.median), 8) << "  " << padLeft(theory, 11) << "  "
                      << padLeft(eff, 5) << "  " << ref << '\n';
        }
        for (std::size_t i = 0; i < footnotes.size(); ++i) std::cout << std::format("  [{}] {}\n", i + 1, footnotes[i]);
    }
    std::cout << "\nGB/s = 10^9 bytes per second. 'Best' is the fastest iteration, 'Eff.' = best / theoretical.\n";
}

void printSystemLoad(const SystemLoad& load, std::size_t count) {
    heading("System load");
    std::cout << std::format(
        "This benchmark was run on a working system, not an idle one. Measured over {:.0f} s just before\n"
        "the tests: CPU {:.0f}% busy, RAM {} of {} in use. The top {} hardware consumers (hwbench excluded) were:\n",
        load.sampleSeconds, load.totalCpuPercent, formatBytes(load.memoryInUseBytes), formatBytes(load.memoryTotalBytes),
        count);

    auto appLabel = [](const AppUsage& a) {
        return a.processes > 1 ? std::format("{} ({} processes)", a.name, a.processes) : a.name;
    };

    // Prints the `count` largest apps by `key`; apps below `minimum` (would print as 0) are left out.
    auto top = [&](std::string_view title, double minimum, auto key, auto describe) {
        std::vector<const AppUsage*> apps;
        for (const auto& a : load.apps)
            if (key(a) >= minimum) apps.push_back(&a);
        std::sort(apps.begin(), apps.end(), [&](const AppUsage* x, const AppUsage* y) { return key(*x) > key(*y); });
        if (apps.size() > count) apps.resize(count);

        std::cout << '\n' << title << '\n';
        if (apps.empty()) std::cout << "  (no measurable use)\n";
        std::size_t width = 0;
        for (const AppUsage* a : apps) width = std::max(width, appLabel(*a).size());
        for (std::size_t i = 0; i < apps.size(); ++i)
            std::cout << std::format("  {}. {}  {}\n", i + 1, pad(appLabel(*apps[i]), width), describe(*apps[i]));
    };

    top("RAM (private working set)", 1024.0 * 1024.0, [](const AppUsage& a) { return static_cast<double>(a.memoryBytes); },
        [](const AppUsage& a) { return padLeft(formatBytes(a.memoryBytes), 9); });
    top("CPU (share of all logical processors)", 0.05, [](const AppUsage& a) { return a.cpuPercent; },
        [](const AppUsage& a) { return padLeft(std::format("{:.1f}%", a.cpuPercent), 6); });
    if (load.gpuCountersAvailable) {
        top("GPU (busiest engine; dedicated GPU memory)", 0.05, [](const AppUsage& a) { return a.gpuPercent; },
            [](const AppUsage& a) {
                std::string text = padLeft(std::format("{:.1f}%", a.gpuPercent), 6);
                if (a.gpuMemoryBytes > 0) text += "  " + padLeft(formatBytes(a.gpuMemoryBytes), 9);
                return text;
            });
    } else {
        std::cout << "\nGPU\n  (GPU usage counters not available: needs Windows 10 1709+ and a WDDM 2.x driver)\n";
    }
}

}  // namespace hwb
