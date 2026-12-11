#pragma once

#include <optional>
#include <string_view>

#include "hwb/core/config.h"
#include "hwb/core/result.h"
#include "hwb/specs/spec_db.h"
#include "hwb/sysinfo/system_info.h"

namespace hwb {

// Everything a benchmark module may read. Modules never talk to each other directly.
struct Context {
    const SystemInfo& system;
    const SpecDb& specs;
    const BenchConfig& config;
    std::optional<Theoretical> ramTheoretical;
};

// A self-contained group of tests (memory, gpu, storage, ...).
// To add a new one: implement this interface in its own library and register it in app/main.cpp.
class IBenchmarkModule {
public:
    virtual ~IBenchmarkModule() = default;
    virtual std::string_view name() const = 0;         // short id used by --modules
    virtual std::string_view description() const = 0;
    virtual void run(const Context& context, ResultSet& results) = 0;
};

// Stores a measurement and prints a one-line progress summary.
void publish(ResultSet& results, Measurement measurement);

}  // namespace hwb
