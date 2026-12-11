#include "hwb/core/stats.h"

#include <algorithm>
#include <numeric>

namespace hwb {

Stats Stats::fromSamples(std::vector<double> values) {
    Stats s;
    if (values.empty()) return s;
    std::sort(values.begin(), values.end());
    const std::size_t n = values.size();
    s.samples = n;
    s.worst = values.front();
    s.best = values.back();
    s.median = (n % 2) ? values[n / 2] : (values[n / 2 - 1] + values[n / 2]) / 2.0;
    s.mean = std::accumulate(values.begin(), values.end(), 0.0) / static_cast<double>(n);
    return s;
}

}  // namespace hwb
