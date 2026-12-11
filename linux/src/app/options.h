#pragma once

#include "bench/module.h"

#include <string>
#include <vector>

namespace hwbl {

struct Options {
    std::vector<std::string> modules;  // empty: all
    std::vector<std::string> gpuApis;  // empty: all
    bool listOnly = false;
    bool help = false;
    std::string specsPath;             // empty: specs.json next to the executable
    std::string reportDir = "results"; // relative paths are relative to the executable
    bool noReport = false;
    BenchConfig bench;
};

// Returns false and sets `error` on invalid arguments.
bool parseOptions(int argc, char** argv, Options& options, std::string& error);
void printUsage();

}  // namespace hwbl
