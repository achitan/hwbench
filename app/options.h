#pragma once

#include <string>
#include <vector>

#include "hwb/core/config.h"

namespace hwb {

struct Options {
    BenchConfig config;
    std::vector<std::string> modules;  // empty = all
    std::string specsPath;             // empty = specs.json next to the executable
    std::string reportDir = "results"; // a copy of the output is saved there (relative = next to the exe)
    bool noReport = false;
    bool listOnly = false;
    bool help = false;
};

// Returns false (after printing an error) on invalid arguments.
bool parseOptions(int argc, char** argv, Options& out);
void printUsage();

}  // namespace hwb
