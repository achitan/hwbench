#include "hwb/memory/memory_module.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <barrier>
#include <cstring>
#include <format>
#include <map>
#include <thread>
#include <vector>

#include "hwb/core/log.h"
#include "hwb/core/timer.h"
#include "hwb/core/units.h"
#include "memory_kernels.h"

namespace hwb {
namespace {

enum class Op { Touch, Read, Write, Copy, Exit };

struct CpuGroup {
    std::string label;
    std::vector<LogicalProcessor> processors;
    std::optional<int> numaNode;       // allocate memory on this node
    double theoreticalShare = 1.0;     // fraction of system DRAM bandwidth this group can reach
    std::string note;
};

std::vector<CpuGroup> buildGroups(const CpuInfo& cpu) {
    std::vector<CpuGroup> groups;
    const auto& all = cpu.processors;
    if (all.empty()) return groups;

    groups.push_back({std::format("All logical CPUs ({} threads)", all.size()), all, std::nullopt, 1.0, ""});

    // One group per socket (multi-socket) or per NUMA node (e.g. sub-NUMA clustering).
    const bool bySocket = cpu.packages > 1;
    if (bySocket || cpu.numaNodes > 1) {
        std::map<int, std::vector<LogicalProcessor>> split;
        for (const auto& lp : all) split[bySocket ? lp.package : lp.numaNode].push_back(lp);
        for (auto& [id, lps] : split) {
            CpuGroup g;
            g.label = std::format("{} {} ({} threads)", bySocket ? "CPU package" : "NUMA node", id, lps.size());
            g.numaNode = lps.front().numaNode;
            g.theoreticalShare = 1.0 / static_cast<double>(split.size());
            g.note = "per-node theoretical assumes memory channels are split evenly between nodes";
            g.processors = std::move(lps);
            groups.push_back(std::move(g));
        }
    }

    // Hybrid CPUs: P-cores and E-cores separately.
    if (cpu.hybrid) {
        std::map<int, std::vector<LogicalProcessor>, std::greater<>> byClass;
        for (const auto& lp : all) byClass[lp.efficiencyClass].push_back(lp);
        bool first = true;
        for (auto& [cls, lps] : byClass) {
            CpuGroup g;
            g.label = std::format("{} (class {}, {} threads)", first ? "Performance cores" : "Efficiency cores", cls,
                                  lps.size());
            g.processors = std::move(lps);
            groups.push_back(std::move(g));
            first = false;
        }
    }

    // Single thread on the fastest core.
    auto fastest = std::max_element(all.begin(), all.end(), [](const auto& a, const auto& b) {
        return a.efficiencyClass < b.efficiencyClass;
    });
    groups.push_back({"Single thread", {*fastest}, std::nullopt, 1.0,
                      "one core usually cannot saturate all memory channels"});
    return groups;
}

void pinCurrentThread(const LogicalProcessor& lp) {
    GROUP_AFFINITY affinity{};
    affinity.Group = lp.group;
    affinity.Mask = KAFFINITY{1} << lp.number;
    SetThreadGroupAffinity(GetCurrentThread(), &affinity, nullptr);
}

struct VirtualBuffer {
    void* ptr = nullptr;
    VirtualBuffer(std::uint64_t bytes, std::optional<int> node) {
        if (node)
            ptr = VirtualAllocExNuma(GetCurrentProcess(), nullptr, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE,
                                     static_cast<DWORD>(*node));
        else
            ptr = VirtualAlloc(nullptr, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    }
    ~VirtualBuffer() {
        if (ptr) VirtualFree(ptr, 0, MEM_RELEASE);
    }
    VirtualBuffer(const VirtualBuffer&) = delete;
    VirtualBuffer& operator=(const VirtualBuffer&) = delete;
};

class MemoryBenchModule final : public IBenchmarkModule {
public:
    std::string_view name() const override { return "memory"; }
    std::string_view description() const override { return "CPU <-> RAM bandwidth (read / write / copy)"; }

    void run(const Context& ctx, ResultSet& results) override {
        const bool avx2 = ctx.system.cpu.hasAvx2;
        for (const auto& group : buildGroups(ctx.system.cpu)) runGroup(ctx, group, avx2, results);
    }

private:
    static std::uint64_t chooseBufferBytes(const Context& ctx) {
        std::uint64_t bytes = ctx.config.memoryBufferBytes;
        // Must be far larger than the caches so we measure DRAM, but must fit comfortably in free memory.
        bytes = std::max<std::uint64_t>(bytes, ctx.system.cpu.l3Bytes * 8);
        MEMORYSTATUSEX status{};
        status.dwLength = sizeof(status);
        if (GlobalMemoryStatusEx(&status)) bytes = std::min<std::uint64_t>(bytes, status.ullAvailPhys / 2);
        return std::max<std::uint64_t>(bytes, 64 * MiB);
    }

    void runGroup(const Context& ctx, const CpuGroup& group, bool avx2, ResultSet& results) {
        const std::size_t threads = group.processors.size();
        const std::uint64_t slice = alignDown(chooseBufferBytes(ctx) / threads, 4 * KiB);
        const std::uint64_t total = slice * threads;
        logInfo(std::format("CPU <-> RAM: {} - {} buffer, {} thread(s), {}", group.label, formatSize(total), threads,
                            avx2 ? "AVX2" : "SSE2"));

        VirtualBuffer buffer(total, group.numaNode);
        if (!buffer.ptr) {
            logWarn(std::format("Could not allocate {} for {}", formatSize(total), group.label));
            return;
        }
        auto* base = static_cast<std::byte*>(buffer.ptr);

        std::atomic<Op> op{Op::Touch};
        std::atomic<std::uint64_t> sink{0};
        std::barrier sync(static_cast<std::ptrdiff_t>(threads + 1));

        std::vector<std::thread> workers;
        workers.reserve(threads);
        for (std::size_t t = 0; t < threads; ++t) {
            workers.emplace_back([&, t] {
                pinCurrentThread(group.processors[t]);
                std::byte* mine = base + t * slice;
                const std::uint64_t half = slice / 2;
                for (;;) {
                    sync.arrive_and_wait();  // start
                    const Op current = op.load(std::memory_order_relaxed);
                    if (current == Op::Exit) break;
                    switch (current) {
                        case Op::Touch: std::memset(mine, 0x11, slice); break;  // first touch: places pages on local node
                        case Op::Read: sink += avx2 ? mem::readAvx2(mine, slice) : mem::readSse2(mine, slice); break;
                        case Op::Write: avx2 ? mem::writeAvx2(mine, slice) : mem::writeSse2(mine, slice); break;
                        case Op::Copy:
                            avx2 ? mem::copyAvx2(mine + half, mine, half) : mem::copySse2(mine + half, mine, half);
                            break;
                        default: break;
                    }
                    sync.arrive_and_wait();  // done
                }
            });
        }

        auto runOp = [&](Op which) {
            op.store(which, std::memory_order_relaxed);
            Stopwatch sw;
            sync.arrive_and_wait();
            sync.arrive_and_wait();
            return sw.seconds();
        };

        runOp(Op::Touch);
        struct Test {
            Op op;
            const char* name;
        };
        const Test tests[] = {{Op::Read, "Read"}, {Op::Write, "Write (non-temporal)"}, {Op::Copy, "Copy (read+write)"}};
        const int iterations = std::max(1, ctx.config.memoryIterations);

        for (const auto& test : tests) {
            runOp(test.op);  // warm-up
            std::vector<double> samples;
            for (int i = 0; i < iterations; ++i) samples.push_back(toGBps(static_cast<double>(total), runOp(test.op)));

            Measurement m;
            m.category = "CPU <-> RAM";
            m.test = test.name;
            m.device = group.label;
            m.gbps = Stats::fromSamples(std::move(samples));
            if (ctx.ramTheoretical) {
                m.theoretical = *ctx.ramTheoretical;
                m.theoretical->gbps *= group.theoreticalShare;
            }
            m.note = group.note;
            publish(results, std::move(m));
        }

        op.store(Op::Exit, std::memory_order_relaxed);
        sync.arrive_and_wait();
        for (auto& w : workers) w.join();
    }

    static std::string formatSize(std::uint64_t bytes) { return std::format("{} MiB", bytes / MiB); }
};

}  // namespace

std::unique_ptr<IBenchmarkModule> makeMemoryModule() { return std::make_unique<MemoryBenchModule>(); }

}  // namespace hwb
