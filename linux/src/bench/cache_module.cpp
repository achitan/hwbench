// Read bandwidth of each cache level: a working set of half the cache is read
// repeatedly, by one thread and by one thread per physical core.

#include "kernels.h"
#include "module.h"

#include "common/strings.h"

#include <algorithm>
#include <cstring>

namespace hwbl {

namespace {

class CacheModule final : public IBenchmarkModule {
public:
    std::string name() const override { return "cache"; }
    std::string description() const override { return "L1 / L2 / L3 cache read bandwidth"; }

    void run(Context& ctx, ResultSet& results) override {
        const CpuInfo& cpu = ctx.system.cpu;
        const KernelSet& k = bestKernels();
        const auto perCore = cpu.onePerCore();
        for (int level = 1; level <= 3; ++level) {
            const std::uint64_t size = cpu.cacheSize(level);
            if (!size) continue;
            const std::string sizeLabel = formatBytes(static_cast<double>(size));
            // A shared cache (L3) is split between the cores that read it at the same time.
            const int sharingCores = std::max(1, std::min(static_cast<int>(perCore.size()), cpu.cacheSharedBy(level) / (cpu.hyperThreading() ? 2 : 1)));

            struct Variant {
                std::string label;
                std::vector<int> cpus;
                std::size_t workingSet;
            };
            std::vector<Variant> variants;
            variants.push_back({"Single thread", {cpu.cpus.front().id}, static_cast<std::size_t>(size / 2)});
            if (perCore.size() > 1)
                variants.push_back({strf("One thread per core (%zu threads)", perCore.size()), perCore,
                                    static_cast<std::size_t>(size / 2 / (level == 3 ? static_cast<std::uint64_t>(sharingCores) : 1))});

            for (const Variant& v : variants) {
                const std::size_t ws = std::max<std::size_t>(alignDown(v.workingSet, 128), 4 * KiB);
                // Enough passes for ~256 MiB per thread per round: long enough to time, short enough to stay cool.
                const std::size_t passes = std::max<std::size_t>(1, (256 * MiB) / ws);
                std::vector<PageBuffer> buffers(v.cpus.size());
                const auto seconds = runPinnedTeam(
                    v.cpus, ctx.config.cacheIters,
                    [&](int t) {
                        buffers[static_cast<std::size_t>(t)] = PageBuffer(ws, false);
                        std::memset(buffers[static_cast<std::size_t>(t)].data(), 1, ws);
                    },
                    [&](int t) {
                        const void* p = buffers[static_cast<std::size_t>(t)].data();
                        std::uint64_t acc = 0;
                        for (std::size_t i = 0; i < passes; ++i) acc ^= k.read(p, ws);
                        consume(acc);
                    });
                std::vector<double> gbps;
                for (double s : seconds) gbps.push_back(toGBps(static_cast<double>(ws * passes * v.cpus.size()), s));
                Measurement m;
                m.category = "CPU caches";
                m.test = strf("L%d read (%s)", level, sizeLabel.c_str());
                m.device = v.label;
                m.stats = summarize(gbps);
                if (cpu.maxMHz > 0)
                    m.note = strf("%.1f bytes/cycle per core at %.0f MHz max clock",
                                  m.stats.best * 1e9 / static_cast<double>(v.cpus.size()) / (cpu.maxMHz * 1e6), cpu.maxMHz);
                publish(results, m);
            }
        }
    }
};

}  // namespace

std::unique_ptr<IBenchmarkModule> createCacheModule() { return std::make_unique<CacheModule>(); }

}  // namespace hwbl
