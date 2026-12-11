// CPU <-> RAM bandwidth: read, non-temporal write and copy, for all logical CPUs,
// one thread per physical core (shows what Hyper-Threading adds), each NUMA node,
// and a single thread.

#include "kernels.h"
#include "module.h"

#include "common/strings.h"

#include <algorithm>
#include <cstring>

namespace hwbl {

namespace {

enum class Op { Read, Write, Copy };

struct Group {
    std::string label;
    std::vector<int> cpus;
    std::string note;
};

class MemoryBandwidthModule final : public IBenchmarkModule {
public:
    std::string name() const override { return "memory"; }
    std::string description() const override { return "CPU <-> RAM bandwidth"; }

    void run(Context& ctx, ResultSet& results) override {
        const CpuInfo& cpu = ctx.system.cpu;
        const KernelSet& k = bestKernels();
        std::size_t total = ctx.config.memBytes;
        total = std::max<std::size_t>(total, 8 * cpu.cacheSize(3));
        logInfo(strf("CPU <-> RAM: %s kernels, %s working set", k.name, formatBytes(static_cast<double>(total)).c_str()));

        std::vector<Group> groups;
        if (cpu.hyperThreading())
            groups.push_back({strf("One thread per core (%d threads)", cpu.cores), cpu.onePerCore(), {}});
        groups.push_back({strf("All logical CPUs (%zu threads)", cpu.cpus.size()), cpu.allLogical(), {}});
        if (cpu.nodes > 1)
            for (int n = 0; n < cpu.nodes; ++n) {
                const auto list = cpu.nodeCpus(n);
                if (!list.empty()) groups.push_back({strf("NUMA node %d (%zu threads)", n, list.size()), list, {}});
            }
        if (cpu.cpus.size() > 1)
            groups.push_back({"Single thread", {cpu.cpus.front().id}, "one core usually cannot saturate all memory channels"});

        const Op ops[] = {Op::Read, Op::Write, Op::Copy};
        const char* names[] = {"Read", "Write (non-temporal)", "Copy (read+write)"};
        double perCore[3] = {0, 0, 0};
        for (const Group& g : groups) {
            for (int o = 0; o < 3; ++o) {
                const auto seconds = measure(g.cpus, ops[o], total, ctx.config.memIters, k);
                std::vector<double> gbps;
                const std::size_t slice = alignDown(total / g.cpus.size(), 4 * KiB);
                for (double s : seconds) gbps.push_back(toGBps(static_cast<double>(slice * g.cpus.size()), s));
                Measurement m;
                m.category = "CPU <-> RAM";
                m.test = names[o];
                m.device = g.label;
                m.stats = summarize(gbps);
                m.theoretical = ctx.ram;
                m.note = g.note;
                if (startsWith(g.label, "One thread per core")) perCore[o] = m.stats.best;
                if (startsWith(g.label, "All logical") && perCore[o] > 0)
                    m.note = strf("Hyper-Threading: %+.1f%% vs one thread per core", 100.0 * (m.stats.best / perCore[o] - 1.0));
                publish(results, m);
            }
        }
    }

private:
    // Each thread works on its own slice, allocated and first-touched by that thread.
    static std::vector<double> measure(const std::vector<int>& cpus, Op op, std::size_t total, int iters, const KernelSet& k) {
        const std::size_t slice = alignDown(total / cpus.size(), 4 * KiB);
        std::vector<PageBuffer> buffers(cpus.size());
        return runPinnedTeam(
            cpus, iters,
            [&](int t) {
                buffers[static_cast<std::size_t>(t)] = PageBuffer(slice, true);
                std::memset(buffers[static_cast<std::size_t>(t)].data(), 1, slice);
            },
            [&](int t) {
                char* p = static_cast<char*>(buffers[static_cast<std::size_t>(t)].data());
                const std::size_t half = alignDown(slice / 2, 128);
                switch (op) {
                    case Op::Read: consume(k.read(p, alignDown(slice, 128))); break;
                    case Op::Write: k.writeStream(p, alignDown(slice, 128)); break;
                    case Op::Copy: k.copyStream(p + half, p, half); break;  // reads half + writes half = slice bytes
                }
            });
    }
};

}  // namespace

std::unique_ptr<IBenchmarkModule> createMemoryModule() { return std::make_unique<MemoryBandwidthModule>(); }

}  // namespace hwbl
