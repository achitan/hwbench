#pragma once

#include <optional>
#include <string>
#include <vector>

#include "hwb/core/stats.h"

namespace hwb {

// A theoretical (manufacturer-published or spec-derived) maximum.
struct Theoretical {
    double gbps = 0.0;
    std::string source;  // where the number comes from, e.g. "DDR4-3200 x 128-bit (SMBIOS)"
};

// One measured data path.
struct Measurement {
    std::string category;  // e.g. "CPU <-> RAM", "CPU -> GPU"
    std::string test;      // e.g. "Read", "Host to device"
    std::string device;    // e.g. "All logical CPUs (12 threads)", "GeForce MX550 [CUDA]"
    Stats gbps;
    std::optional<Theoretical> theoretical;
    std::string note;
};

using ResultSet = std::vector<Measurement>;

}  // namespace hwb
