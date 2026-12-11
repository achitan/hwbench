#pragma once

#include <cstddef>
#include <vector>

namespace hwb {

// Summary of repeated throughput samples (higher is better).
struct Stats {
    double best = 0.0;
    double median = 0.0;
    double mean = 0.0;
    double worst = 0.0;
    std::size_t samples = 0;

    static Stats fromSamples(std::vector<double> values);
};

}  // namespace hwb
