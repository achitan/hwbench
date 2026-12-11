#pragma once

#include "basics.h"

#include <optional>
#include <string>
#include <vector>

namespace hwbl {

struct Theoretical {
    double value = 0;    // same unit as the measurement
    std::string source;  // where the value comes from, printed as a footnote
};

struct Measurement {
    std::string category;  // table, e.g. "CPU <-> RAM"
    std::string test;      // e.g. "Read"
    std::string device;    // e.g. "All logical CPUs (8 threads)"
    std::string unit = "GB/s";
    bool higherIsBetter = true;
    Stats stats;
    std::optional<Theoretical> theoretical;
    std::string note;
};

struct ResultSet {
    std::vector<Measurement> items;
};

// Number formatted for its unit: "21.30" GB/s, "85.2" ns, "9200" IOPS.
std::string formatValue(double value, const std::string& unit);

// Stores a measurement and prints a one-line progress summary.
void publish(ResultSet& results, Measurement m);

}  // namespace hwbl
