#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "hwb/core/units.h"

namespace hwb {

// Tunables shared by all benchmark modules. Filled from the command line.
struct BenchConfig {
    // CPU <-> RAM
    std::uint64_t memoryBufferBytes = 1 * GiB;
    int memoryIterations = 5;

    // GPU
    std::uint64_t gpuBufferBytes = 256 * MiB;
    int gpuIterations = 10;
    std::vector<std::string> gpuApis;  // lower-case API names; empty = every compiled-in backend

    // Storage
    std::uint64_t storageFileBytes = 2 * GiB;
    std::uint64_t storageBlockBytes = 1 * MiB;
    int storageQueueDepth = 8;
    int storageIterations = 3;
    std::string storageDir;  // if set, only this directory is tested

    // SSD -> RAM -> GPU pipeline
    std::uint64_t pipelineChunkBytes = 8 * MiB;
    int pipelineSlots = 8;
};

}  // namespace hwb
