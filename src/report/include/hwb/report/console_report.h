#pragma once

#include <optional>

#include "hwb/core/result.h"
#include "hwb/specs/spec_db.h"
#include "hwb/sysinfo/system_info.h"
#include "hwb/sysinfo/system_load.h"

namespace hwb {

void printSystemSummary(const SystemInfo& system, const SpecDb& specs, const std::optional<Theoretical>& ram);
void printResults(const ResultSet& results);

// "This benchmark was run on a working system..." with the top `count` consumers of RAM, CPU and GPU.
void printSystemLoad(const SystemLoad& load, std::size_t count = 5);

}  // namespace hwb
