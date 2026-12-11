// Load-to-use latency: a single thread follows a random cyclic chain of pointers,
// one per 64-byte cache line, so every load depends on the previous one and the
// hardware prefetchers cannot guess the next address.

#include "kernels.h"
#include "module.h"

#include "common/strings.h"

#include <algorithm>
#include <cstdint>
#include <random>

namespace hwbl {

namespace {

constexpr std::size_t kLine = 64;

// Builds one random cycle over all lines (Sattolo's algorithm).
void buildChain(void* base, std::size_t bytes, std::uint64_t seed) {
    const std::size_t lines = bytes / kLine;
    std::vector<std::uint32_t> order(lines);
    for (std::size_t i = 0; i < lines; ++i) order[i] = static_cast<std::uint32_t>(i);
    std::mt19937_64 rng(seed);
    for (std::size_t i = lines - 1; i > 0; --i) {
        std::uniform_int_distribution<std::size_t> pick(0, i - 1);
        std::swap(order[i], order[pick(rng)]);
    }
    auto* bytesPtr = static_cast<char*>(base);
    for (std::size_t i = 0; i < lines; ++i) {
        void** slot = reinterpret_cast<void**>(bytesPtr + order[i] * kLine);
        *slot = bytesPtr + order[(i + 1) % lines] * kLine;
    }
}

__attribute__((noinline)) void* chase(void* start, std::size_t steps) {
    void* p = start;
    for (std::size_t i = 0; i < steps; i += 8) {
        p = *static_cast<void**>(p);
        p = *static_cast<void**>(p);
        p = *static_cast<void**>(p);
        p = *static_cast<void**>(p);
        p = *static_cast<void**>(p);
        p = *static_cast<void**>(p);
        p = *static_cast<void**>(p);
        p = *static_cast<void**>(p);
    }
    return p;
}

class LatencyModule final : public IBenchmarkModule {
public:
    std::string name() const override { return "latency"; }
    std::string description() const override { return "cache and RAM latency (pointer chasing)"; }

    void run(Context& ctx, ResultSet& results) override {
        const CpuInfo& cpu = ctx.system.cpu;
        const std::string& thp = ctx.system.memory.transparentHugePages;
        const bool hugePages = thp == "always" || thp == "madvise";

        struct Level {
            std::string test;
            std::size_t bytes;
            std::size_t steps;
        };
        std::vector<Level> levels;
        for (int l = 1; l <= 3; ++l)
            if (const std::uint64_t size = cpu.cacheSize(l))
                levels.push_back({strf("L%d (%s working set)", l, formatBytes(static_cast<double>(size / 2)).c_str()),
                                  static_cast<std::size_t>(size / 2), l == 1 ? 40000000u : l == 2 ? 30000000u : 15000000u});
        const std::size_t ramBytes = std::max<std::size_t>(256 * MiB, static_cast<std::size_t>(16 * cpu.cacheSize(3)));
        levels.push_back({strf("RAM (%s working set)", formatBytes(static_cast<double>(ramBytes)).c_str()), ramBytes, 3000000});

        const int cpuId = cpu.cpus.front().id;
        for (const Level& lv : levels) {
            PageBuffer buffer(lv.bytes, hugePages && lv.bytes >= 4 * MiB);
            buildChain(buffer.data(), lv.bytes, 0x9E3779B97F4A7C15ull ^ lv.bytes);
            void* cursor = buffer.data();
            const auto seconds = runPinnedTeam(
                {cpuId}, ctx.config.latencyIters, [](int) {},
                [&](int) { cursor = chase(cursor, lv.steps); });
            consume(reinterpret_cast<std::uintptr_t>(cursor));
            std::vector<double> ns;
            for (double s : seconds) ns.push_back(s * 1e9 / static_cast<double>(lv.steps));
            Measurement m;
            m.category = "Memory latency";
            m.test = lv.test;
            m.device = "Single thread";
            m.unit = "ns";
            m.higherIsBetter = false;
            m.stats = summarize(ns, false);
            if (cpu.maxMHz > 0) m.note = strf("about %.0f cycles at %.0f MHz", m.stats.best * cpu.maxMHz / 1000.0, cpu.maxMHz);
            if (lv.bytes == ramBytes && !hugePages)
                m.note += std::string(m.note.empty() ? "" : "; ") + "4 KiB pages: includes TLB misses";
            publish(results, m);
        }
    }
};

}  // namespace

std::unique_ptr<IBenchmarkModule> createLatencyModule() { return std::make_unique<LatencyModule>(); }

}  // namespace hwbl
