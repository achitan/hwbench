#pragma once

#include <optional>

#include "hwb/core/result.h"
#include "hwb/specs/spec_db.h"
#include "hwb/sysinfo/system_info.h"

namespace hwb {

void printSystemSummary(const SystemInfo& system, const SpecDb& specs, const std::optional<Theoretical>& ram);
void printResults(const ResultSet& results);

}  // namespace hwb
