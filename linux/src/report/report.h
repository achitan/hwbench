#pragma once

#include "common/result.h"
#include "specs/spec_db.h"
#include "sysinfo/system_info.h"
#include "sysinfo/system_load.h"

#include <optional>
#include <string>
#include <vector>

namespace hwbl {

void printHeading(const std::string& title);
void printSystemSummary(const SystemInfo& system, const SpecDb& specs, const std::optional<Theoretical>& ram);
void printResults(const ResultSet& results);
// "This benchmark was run on a working system..." plus the top `count` RAM, CPU and GPU users.
void printSystemLoad(const SystemLoad& load, std::size_t count = 5);

}  // namespace hwbl
