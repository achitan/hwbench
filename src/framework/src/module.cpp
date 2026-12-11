#include "hwb/framework/module.h"

#include <format>

#include "hwb/core/log.h"

namespace hwb {

void publish(ResultSet& results, Measurement m) {
    std::string line = std::format("{} | {} | {}: {:.2f} GB/s (median {:.2f})", m.category, m.device, m.test,
                                   m.gbps.best, m.gbps.median);
    if (m.theoretical && m.theoretical->gbps > 0)
        line += std::format(" / theoretical {:.2f} GB/s ({:.0f}%)", m.theoretical->gbps,
                            100.0 * m.gbps.best / m.theoretical->gbps);
    logInfo(line);
    results.push_back(std::move(m));
}

}  // namespace hwb
