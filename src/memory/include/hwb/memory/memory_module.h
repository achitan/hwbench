#pragma once

#include <memory>

#include "hwb/framework/module.h"

namespace hwb {

// CPU <-> RAM bandwidth: read, non-temporal write and copy, for all CPUs together,
// for each package / NUMA node, for each core type on hybrid CPUs, and for a single thread.
std::unique_ptr<IBenchmarkModule> makeMemoryModule();

}  // namespace hwb
