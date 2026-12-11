#pragma once

#include <string>
#include <vector>

#include "hwb/core/config.h"

namespace hwb {

struct Options {
    BenchConfig config;
    std::vector<std::string> modules;  // empty = all
    std::string specsPath;             // empty = specs.json next to the executable
    bool listOnly = false;
    bool help = false;
};

// Returns false (after printing an error) on invalid arguments.
bool parseOptions(int argc, char** argv, Options& out);
void printUsage();

}  // namespace hwb
