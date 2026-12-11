#pragma once

#include <memory>

#include "hwb/framework/module.h"

namespace hwb {

// CPU -> GPU, GPU -> CPU and GPU VRAM copy bandwidth on every GPU, through every available API.
std::unique_ptr<IBenchmarkModule> makeGpuModule();

}  // namespace hwb
