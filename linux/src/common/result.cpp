#include "result.h"

#include "strings.h"

namespace hwbl {

std::string formatValue(double value, const std::string& unit) {
    if (unit == "IOPS") return strf("%.0f", value);
    if (unit == "ns" || unit == "us") return value < 10 ? strf("%.2f", value) : strf("%.1f", value);
    return strf("%.2f", value);
}

void publish(ResultSet& results, Measurement m) {
    std::string line = m.test + " | " + m.device + ": " + formatValue(m.stats.best, m.unit) + " " + m.unit;
    if (m.theoretical && m.theoretical->value > 0 && m.higherIsBetter)
        line += strf(" (%.0f%% of %s)", 100.0 * m.stats.best / m.theoretical->value,
                     formatValue(m.theoretical->value, m.unit).c_str());
    logInfo(line);
    results.items.push_back(std::move(m));
}

}  // namespace hwbl
