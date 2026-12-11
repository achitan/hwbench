#include "options.h"

#include "common/strings.h"

#include <cstdlib>
#include <iostream>

namespace hwbl {

namespace {

bool toNumber(const std::string& s, double& out) {
    char* end = nullptr;
    out = std::strtod(s.c_str(), &end);
    return end && *end == '\0' && out > 0;
}

std::vector<std::string> toList(const std::string& s) {
    std::vector<std::string> out;
    for (const auto& part : split(s, ','))
        if (!trim(part).empty()) out.push_back(toLower(trim(part)));
    return out;
}

}  // namespace

bool parseOptions(int argc, char** argv, Options& o, std::string& error) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto value = [&](std::string& out) {
            if (i + 1 >= argc) {
                error = arg + " needs a value";
                return false;
            }
            out = argv[++i];
            return true;
        };
        auto number = [&](double& out) {
            std::string v;
            if (!value(v)) return false;
            if (!toNumber(v, out)) {
                error = arg + ": not a positive number: " + v;
                return false;
            }
            return true;
        };
        std::string v;
        double n = 0;
        if (arg == "-h" || arg == "--help") o.help = true;
        else if (arg == "--list") o.listOnly = true;
        else if (arg == "--no-report") o.noReport = true;
        else if (arg == "--modules") { if (!value(v)) return false; o.modules = toList(v); }
        else if (arg == "--gpu-api") { if (!value(v)) return false; o.gpuApis = toList(v); }
        else if (arg == "--specs") { if (!value(o.specsPath)) return false; }
        else if (arg == "--report-dir") { if (!value(o.reportDir)) return false; }
        else if (arg == "--storage-dir") { if (!value(o.bench.storageDir)) return false; }
        else if (arg == "--mem-size") { if (!number(n)) return false; o.bench.memBytes = static_cast<std::size_t>(n * MiB); }
        else if (arg == "--mem-iters") { if (!number(n)) return false; o.bench.memIters = static_cast<int>(n); }
        else if (arg == "--gpu-size") { if (!number(n)) return false; o.bench.gpuBytes = static_cast<std::size_t>(n * MiB); }
        else if (arg == "--gpu-iters") { if (!number(n)) return false; o.bench.gpuIters = static_cast<int>(n); }
        else if (arg == "--storage-size") { if (!number(n)) return false; o.bench.storageBytes = static_cast<std::size_t>(n * MiB); }
        else if (arg == "--storage-block") { if (!number(n)) return false; o.bench.storageBlock = alignUp(static_cast<std::size_t>(n * KiB), 4 * KiB); }
        else if (arg == "--storage-qd") { if (!number(n)) return false; o.bench.storageQd = static_cast<int>(n); }
        else if (arg == "--storage-iters") { if (!number(n)) return false; o.bench.storageIters = static_cast<int>(n); }
        else if (arg == "--random-seconds") { if (!number(n)) return false; o.bench.randomSeconds = n; }
        else if (arg == "--chunk") { if (!number(n)) return false; o.bench.chunkBytes = static_cast<std::size_t>(n * MiB); }
        else {
            error = "unknown option: " + arg;
            return false;
        }
    }
    for (const auto& m : o.modules)
        if (m != "memory" && m != "cache" && m != "latency" && m != "gpu" && m != "storage") {
            error = "unknown module: " + m;
            return false;
        }
    for (const auto& a : o.gpuApis)
        if (a != "cuda" && a != "opengl") {
            error = "unknown GPU API: " + a;
            return false;
        }
    return true;
}

void printUsage() {
    std::cout << R"(hwbench (Linux) - hardware throughput benchmark for older PCs

Usage: hwbench [options]

  --modules <list>        Modules to run: memory,cache,latency,gpu,storage (default: all)
  --list                  Only print the detected hardware and GPU devices, run no tests
  --specs <file>          Spec database (default: specs.json next to hwbench)
  --report-dir <dir>      Folder for the saved report <host>_<date>_<time>.txt
                          (default: "results" next to hwbench)
  --no-report             Do not save a report file

  --mem-size <MiB>        CPU<->RAM working set            (default 512)
  --mem-iters <n>         CPU<->RAM iterations per test    (default 5)

  --gpu-api <list>        GPU APIs to use: cuda,opengl     (default: both)
  --gpu-size <MiB>        GPU transfer size                (default 64)
  --gpu-iters <n>         GPU iterations per test          (default 10)

  --storage-dir <path>    Only test this directory's filesystem (default: every disk)
  --storage-size <MiB>    Temporary test file size         (default 1024)
  --storage-block <KiB>   Sequential I/O block size        (default 1024)
  --storage-qd <n>        Sequential requests in flight    (default 4)
  --storage-iters <n>     Read / disk->GPU passes          (default 2)
  --random-seconds <s>    Duration of each random 4K test  (default 3)
  --chunk <MiB>           Disk->GPU pipeline chunk size    (default 8)

  -h, --help              Show this help

Run with sudo to read the memory module speeds (SMBIOS) and to test disks whose
filesystems your user cannot write to. Use "sudo -E" to keep $DISPLAY for OpenGL.
)";
}

}  // namespace hwbl
