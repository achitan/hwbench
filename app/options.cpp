#include "options.h"

#include <charconv>
#include <iostream>
#include <string_view>

#include "hwb/core/strings.h"
#include "hwb/core/units.h"

namespace hwb {
namespace {

bool parseInt(std::string_view text, long long& value) {
    auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    return ec == std::errc{} && ptr == text.data() + text.size() && value > 0;
}

}  // namespace

void printUsage() {
    std::cout << R"(hwbench - hardware throughput benchmark

Usage: hwbench [options]

  --modules <list>        Comma-separated modules to run: memory,gpu,storage (default: all)
  --list                  Only print the detected hardware, run no tests
  --specs <file>          Spec database (default: specs.json next to hwbench.exe)
  --report-dir <dir>      Folder for the saved report <COMPUTERNAME>_<date>_<time>.txt
                          (default: "results" next to hwbench.exe; relative paths are
                          taken relative to hwbench.exe)
  --no-report             Do not save a report file

  --mem-size <MiB>        CPU<->RAM buffer size            (default 1024)
  --mem-iters <n>         CPU<->RAM iterations per test    (default 5)

  --gpu-api <list>        GPU APIs to use: d3d12,cuda,vulkan (default: all compiled in)
  --gpu-size <MiB>        GPU transfer size                (default 256)
  --gpu-iters <n>         GPU iterations per test          (default 10)

  --storage-dir <path>    Only test this directory's volume (default: every disk)
  --storage-size <MiB>    Temporary test file size         (default 2048)
  --storage-block <KiB>   Sequential I/O block size        (default 1024)
  --storage-qd <n>        Outstanding I/Os                 (default 8)
  --storage-iters <n>     Read / pipeline passes           (default 3)
  --chunk <MiB>           SSD->GPU pipeline chunk size     (default 8)

  -h, --help              Show this help
)";
}

bool parseOptions(int argc, char** argv, Options& out) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        auto value = [&](std::string_view& v) -> bool {
            if (i + 1 >= argc) {
                std::cerr << "Missing value for " << arg << "\n";
                return false;
            }
            v = argv[++i];
            return true;
        };
        auto number = [&](long long& n) -> bool {
            std::string_view v;
            if (!value(v)) return false;
            if (!parseInt(v, n)) {
                std::cerr << "Invalid number for " << arg << ": " << v << "\n";
                return false;
            }
            return true;
        };

        std::string_view v;
        long long n = 0;
        auto& c = out.config;
        if (arg == "-h" || arg == "--help" || arg == "/?") {
            out.help = true;
        } else if (arg == "--list") {
            out.listOnly = true;
        } else if (arg == "--modules") {
            if (!value(v)) return false;
            for (auto& m : split(v, ',')) out.modules.push_back(toLower(m));
        } else if (arg == "--specs") {
            if (!value(v)) return false;
            out.specsPath = v;
        } else if (arg == "--report-dir") {
            if (!value(v)) return false;
            out.reportDir = v;
        } else if (arg == "--no-report") {
            out.noReport = true;
        } else if (arg == "--mem-size") {
            if (!number(n)) return false;
            c.memoryBufferBytes = static_cast<std::uint64_t>(n) * MiB;
        } else if (arg == "--mem-iters") {
            if (!number(n)) return false;
            c.memoryIterations = static_cast<int>(n);
        } else if (arg == "--gpu-api") {
            if (!value(v)) return false;
            for (auto& a : split(v, ',')) c.gpuApis.push_back(toLower(a));
        } else if (arg == "--gpu-size") {
            if (!number(n)) return false;
            c.gpuBufferBytes = static_cast<std::uint64_t>(n) * MiB;
        } else if (arg == "--gpu-iters") {
            if (!number(n)) return false;
            c.gpuIterations = static_cast<int>(n);
        } else if (arg == "--storage-dir") {
            if (!value(v)) return false;
            c.storageDir = v;
        } else if (arg == "--storage-size") {
            if (!number(n)) return false;
            c.storageFileBytes = static_cast<std::uint64_t>(n) * MiB;
        } else if (arg == "--storage-block") {
            if (!number(n)) return false;
            c.storageBlockBytes = static_cast<std::uint64_t>(n) * KiB;
        } else if (arg == "--storage-qd") {
            if (!number(n)) return false;
            c.storageQueueDepth = static_cast<int>(n);
        } else if (arg == "--storage-iters") {
            if (!number(n)) return false;
            c.storageIterations = static_cast<int>(n);
        } else if (arg == "--chunk") {
            if (!number(n)) return false;
            c.pipelineChunkBytes = static_cast<std::uint64_t>(n) * MiB;
        } else {
            std::cerr << "Unknown option: " << arg << " (use --help)\n";
            return false;
        }
    }
    return true;
}

}  // namespace hwb
