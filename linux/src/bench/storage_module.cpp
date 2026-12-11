// Disk tests on every disk with a writable filesystem: sequential write and read,
// random 4 KiB reads (QD1 latency, QD32 throughput) and disk -> RAM -> GPU streaming.
//
// A temporary file is created with O_DIRECT (no page cache) and unlinked at once,
// so the kernel removes it even if hwbench is killed.

#include "direct_io.h"
#include "module.h"

#include "common/strings.h"
#include "specs/theoretical.h"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

namespace hwbl {

namespace {

struct Target {
    std::string directory;
    std::string label;          // "sda Samsung SSD 840 EVO (SATA SSD)"
    const DiskInfo* disk = nullptr;
};

std::uint64_t freeBytes(const std::string& dir) {
    struct statvfs v {};
    if (::statvfs(dir.c_str(), &v) != 0) return 0;
    return static_cast<std::uint64_t>(v.f_bavail) * v.f_frsize;
}

bool usableDir(const std::string& dir, dev_t device, std::uint64_t needed) {
    struct stat st {};
    return !dir.empty() && ::stat(dir.c_str(), &st) == 0 && S_ISDIR(st.st_mode) && st.st_dev == device &&
           ::access(dir.c_str(), W_OK) == 0 && freeBytes(dir) >= needed;
}

std::string diskLabel(const DiskInfo& d) {
    std::string model = d.model;
    if (!d.vendor.empty() && d.vendor != "ATA" && model.find(d.vendor) == std::string::npos) model = d.vendor + " " + model;
    return d.name + " " + model + " (" + d.kindLabel() + ")";
}

std::vector<Target> findTargets(const Context& ctx, std::uint64_t needed) {
    std::vector<Target> out;
    const auto& disks = ctx.system.disks;
    if (!ctx.config.storageDir.empty()) {
        Target t;
        t.directory = ctx.config.storageDir;
        struct stat st {};
        if (::stat(t.directory.c_str(), &st) == 0)
            for (const auto& d : disks)
                for (const auto& v : d.volumes)
                    if (v.device == st.st_dev && !t.disk) t.disk = &d;
        t.label = t.disk ? diskLabel(*t.disk) : t.directory;
        out.push_back(t);
        return out;
    }
    const char* home = std::getenv("HOME");
    for (const auto& d : disks) {
        if (d.removable && d.transport == "USB") continue;  // the stick hwbench may run from
        Target t;
        t.disk = &d;
        t.label = diskLabel(d);
        for (const auto& v : d.volumes) {
            if (v.readOnly) continue;
            for (const std::string& dir : {std::string(home ? home : ""), std::string("/tmp"), std::string("/var/tmp"),
                                           v.mountPoint}) {
                if (usableDir(dir, v.device, needed)) {
                    t.directory = dir;
                    break;
                }
            }
            if (!t.directory.empty()) break;
        }
        if (d.volumes.empty()) {
            logInfo(t.label + ": no mounted filesystem; skipped");
            continue;
        }
        if (t.directory.empty()) {
            logWarn(t.label + ": no writable filesystem with " + formatBytes(static_cast<double>(needed)) +
                    " free; skipped (use --storage-dir, or sudo)");
            continue;
        }
        out.push_back(t);
    }
    return out;
}

// Incompressible data: old SandForce-based SSDs compress what they store.
void fillRandom(void* buffer, std::size_t bytes) {
    auto* p = static_cast<std::uint64_t*>(buffer);
    std::uint64_t x = 0x9E3779B97F4A7C15ull;
    for (std::size_t i = 0; i < bytes / 8; ++i) {
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
        p[i] = x;
    }
}

class StorageModule final : public IBenchmarkModule {
public:
    std::string name() const override { return "storage"; }
    std::string description() const override { return "disk sequential / random I/O and disk -> GPU streaming"; }

    void run(Context& ctx, ResultSet& results) override {
        const BenchConfig& cfg = ctx.config;
        const std::size_t fileBytes = alignDown(cfg.storageBytes, cfg.storageBlock);
        for (const Target& t : findTargets(ctx, fileBytes + 256 * MiB)) testTarget(ctx, t, fileBytes, results);
    }

private:
    void testTarget(Context& ctx, const Target& t, std::size_t fileBytes, ResultSet& results) {
        const BenchConfig& cfg = ctx.config;
        const std::string path = t.directory + "/hwbench_" + std::to_string(::getpid()) + ".tmp";
        const int fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_EXCL | O_DIRECT | O_CLOEXEC, 0600);
        if (fd < 0) {
            logWarn(t.label + ": cannot create " + path + " with O_DIRECT: " + std::strerror(errno));
            return;
        }
        ::unlink(path.c_str());  // the file lives until fd is closed
        logInfo(strf("%s: %s test file in %s", t.label.c_str(), formatBytes(static_cast<double>(fileBytes)).c_str(),
                     t.directory.c_str()));
        ::posix_fallocate(fd, 0, static_cast<off_t>(fileBytes));

        const unsigned depth = static_cast<unsigned>(std::max(1, cfg.storageQd));
        PageBuffer io(cfg.storageBlock * depth, false);
        fillRandom(io.data(), io.size());

        auto theory = [&](DiskOp op) { return t.disk ? storageTheoretical(*t.disk, ctx.specs, op) : std::nullopt; };
        auto make = [&](const std::string& test, const std::string& unit) {
            Measurement m;
            m.category = "Disk";
            m.test = test;
            m.device = t.label;
            m.unit = unit;
            return m;
        };

        // Write: the first pass allocates the blocks, the second (overwrite) is measured.
        sequentialPass(fd, true, fileBytes, cfg.storageBlock, depth, io.data());
        const SequentialResult w = sequentialPass(fd, true, fileBytes, cfg.storageBlock, depth, io.data());
        if (!w.error.empty()) {
            logWarn(t.label + ": write failed: " + w.error);
            ::close(fd);
            return;
        }
        Measurement mw = make("Sequential write", "GB/s");
        mw.stats = summarize({toGBps(static_cast<double>(fileBytes), w.seconds)});
        mw.theoretical = theory(DiskOp::SequentialWrite);
        mw.note = strf("%s blocks, QD%u, includes fdatasync", formatBytes(static_cast<double>(cfg.storageBlock)).c_str(), depth);
        publish(results, mw);

        std::vector<double> reads;
        for (int i = 0; i < cfg.storageIters; ++i) {
            const SequentialResult r = sequentialPass(fd, false, fileBytes, cfg.storageBlock, depth, io.data());
            if (!r.error.empty()) {
                logWarn(t.label + ": read failed: " + r.error);
                break;
            }
            reads.push_back(toGBps(static_cast<double>(fileBytes), r.seconds));
        }
        if (!reads.empty()) {
            Measurement mr = make("Sequential read", "GB/s");
            mr.stats = summarize(reads);
            mr.theoretical = theory(DiskOp::SequentialRead);
            mr.note = strf("%s blocks, QD%u", formatBytes(static_cast<double>(cfg.storageBlock)).c_str(), depth);
            publish(results, mr);
        }

        // Random 4 KiB reads.
        PageBuffer small(32 * 4096, false);
        const RandomResult qd1 = randomReads(fd, fileBytes, 1, cfg.randomSeconds, small.data());
        const RandomResult qd32 = qd1.error.empty() ? randomReads(fd, fileBytes, 32, cfg.randomSeconds, small.data()) : qd1;
        const std::string span = "within the " + formatBytes(static_cast<double>(fileBytes)) + " test file";
        if (!qd1.error.empty()) {
            logWarn(t.label + ": random reads failed: " + qd1.error);
        } else {
            Measurement lat = make("Random 4K read latency, QD1", "us");
            lat.higherIsBetter = false;
            lat.stats = summarize({qd1.meanLatencyUs}, false);
            lat.note = "mean, " + span;
            publish(results, lat);
            Measurement i1 = make("Random 4K read, QD1", "IOPS");
            i1.stats = summarize({qd1.iops});
            publish(results, i1);
            if (qd32.error.empty()) {
                Measurement i32 = make("Random 4K read, QD32", "IOPS");
                i32.stats = summarize({qd32.iops});
                i32.theoretical = theory(DiskOp::RandomRead);
                if (t.disk && t.disk->rotational) i32.note = "HDD: seeks " + span + " only; full-disk seeks are slower";
                publish(results, i32);
            }
        }

        for (auto& gpu : ctx.gpus) streamToGpu(ctx, t, fd, fileBytes, *gpu, theory(DiskOp::SequentialRead), results);
        ::close(fd);
    }

    void streamToGpu(Context& ctx, const Target& t, int fd, std::size_t fileBytes, IGpuDevice& gpu,
                     const std::optional<Theoretical>& diskRead, ResultSet& results) {
        const BenchConfig& cfg = ctx.config;
        const std::size_t chunk = std::max<std::size_t>(alignDown(cfg.chunkBytes, 4096), 4096);
        const int slots = 4;
        const std::string label = gpuLabel(gpu.info());
        std::string error;
        if (!gpu.beginStream(chunk, slots, error)) {
            logWarn(t.label + " -> " + label + ": " + error);
            return;
        }
        std::vector<double> gbps;
        for (int pass = 0; pass < std::max(1, cfg.storageIters) && error.empty(); ++pass) {
            AioQueue queue(static_cast<unsigned>(slots));
            std::size_t next = 0, done = 0;
            const double t0 = nowSeconds();
            auto issue = [&](int slot) {
                const std::size_t len = std::min(chunk, fileBytes - next);
                if (!queue.submit(fd, false, gpu.slotHostBuffer(slot), len, static_cast<off_t>(next),
                                  (static_cast<std::uint64_t>(slot) << 32) | len))
                    error = std::string("io_submit: ") + std::strerror(errno);
                next += len;
            };
            for (int s = 0; s < slots && next < fileBytes; ++s) issue(s);
            while (done < fileBytes && error.empty()) {
                for (const auto& c : queue.reap()) {
                    const int slot = static_cast<int>(c.tag >> 32);
                    const long len = static_cast<long>(c.tag & 0xFFFFFFFFu);
                    if (c.result != len) {
                        error = c.result < 0 ? std::strerror(static_cast<int>(-c.result)) : "short read";
                        break;
                    }
                    gpu.uploadSlot(slot, static_cast<std::size_t>(len));
                    done += static_cast<std::size_t>(len);
                    if (next < fileBytes) {
                        gpu.waitSlot(slot);  // the upload must have read the buffer before it is refilled
                        issue(slot);
                    }
                }
            }
            for (int s = 0; s < slots; ++s) gpu.waitSlot(s);
            if (error.empty()) gbps.push_back(toGBps(static_cast<double>(fileBytes), nowSeconds() - t0));
        }
        gpu.endStream();
        if (!error.empty()) {
            logWarn(t.label + " -> " + label + ": " + error);
            return;
        }

        Measurement m;
        m.category = "Disk -> RAM -> GPU";
        m.test = "Stream " + formatBytes(static_cast<double>(chunk)) + " chunks";
        m.device = t.disk ? t.disk->name + " -> " + label : label;
        m.stats = summarize(gbps);
        // The slower of the disk and the GPU link limits the pipeline.
        std::optional<Theoretical> link = gpuLinkTheoretical(ctx, matchPciDevice(ctx.system, gpu.info()));
        if (diskRead && (!link || diskRead->value <= link->value)) m.theoretical = diskRead;
        else m.theoretical = link;
        m.note = "via " + gpu.info().hostMemory;
        publish(results, m);
    }
};

}  // namespace

std::unique_ptr<IBenchmarkModule> createStorageModule() { return std::make_unique<StorageModule>(); }

}  // namespace hwbl
