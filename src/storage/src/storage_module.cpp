#include "hwb/storage/storage_module.h"

#include <windows.h>

#include <algorithm>
#include <format>

#include "direct_io.h"
#include "hwb/core/log.h"
#include "hwb/core/strings.h"
#include "hwb/core/units.h"
#include "hwb/gpu/backend_registry.h"
#include "hwb/gpu/gpu_theoretical.h"
#include "hwb/specs/theoretical.h"

namespace hwb {
namespace {

struct Target {
    const DiskInfo* disk = nullptr;  // may be null if --storage-dir points somewhere we could not map
    std::wstring directory;
};

std::wstring volumeOf(const std::wstring& path) {
    wchar_t mount[MAX_PATH] = {};
    if (!GetVolumePathNameW(path.c_str(), mount, MAX_PATH)) return {};
    return mount;
}

bool samePath(const std::wstring& a, const std::wstring& b) { return equalsIgnoreCase(toUtf8(a), toUtf8(b)); }

const DiskInfo* diskForVolume(const std::vector<DiskInfo>& disks, const std::wstring& volume) {
    for (const auto& d : disks)
        for (const auto& mp : d.mountPoints)
            if (samePath(mp, volume)) return &d;
    return nullptr;
}

std::uint64_t freeBytes(const std::wstring& dir) {
    ULARGE_INTEGER avail{};
    return GetDiskFreeSpaceExW(dir.c_str(), &avail, nullptr, nullptr) ? avail.QuadPart : 0;
}

std::vector<Target> selectTargets(const Context& ctx) {
    std::vector<Target> targets;
    const auto& disks = ctx.system.disks;

    if (!ctx.config.storageDir.empty()) {
        const std::wstring dir = toWide(ctx.config.storageDir);
        targets.push_back({diskForVolume(disks, volumeOf(dir)), dir});
        return targets;
    }

    const std::wstring tempVolume = volumeOf(ctx.system.tempDirectory);
    for (const auto& disk : disks) {
        if (disk.mountPoints.empty()) {
            logInfo(std::format("Storage: skipping disk #{} {} (no mounted fixed volume)", disk.number, disk.model));
            continue;
        }
        // Use %TEMP% on the system disk (always writable); otherwise the volume with the most free space.
        std::wstring dir;
        for (const auto& mp : disk.mountPoints)
            if (samePath(mp, tempVolume)) dir = ctx.system.tempDirectory;
        if (dir.empty())
            dir = *std::max_element(disk.mountPoints.begin(), disk.mountPoints.end(),
                                    [](const auto& a, const auto& b) { return freeBytes(a) < freeBytes(b); });
        targets.push_back({&disk, dir});
    }
    return targets;
}

std::wstring joinPath(std::wstring dir, const std::wstring& file) {
    if (!dir.empty() && dir.back() != L'\\' && dir.back() != L'/') dir += L'\\';
    return dir + file;
}

class StorageModule final : public IBenchmarkModule {
public:
    std::string_view name() const override { return "storage"; }
    std::string_view description() const override {
        return "SSD sequential read/write and SSD -> RAM -> GPU streaming";
    }

    void run(const Context& ctx, ResultSet& results) override {
        const auto targets = selectTargets(ctx);
        if (targets.empty()) {
            logWarn("Storage: no testable volume found");
            return;
        }
        auto gpus = enumerateAllGpuDevices(ctx.config.gpuApis);
        for (const auto& target : targets) {
            try {
                runTarget(ctx, target, gpus, results);
            } catch (const std::exception& e) {
                logError(std::format("Storage {}: {}", toUtf8(target.directory), e.what()));
            }
        }
    }

private:
    void runTarget(const Context& ctx, const Target& target, std::vector<std::unique_ptr<IGpuDevice>>& gpus,
                   ResultSet& results) {
        const auto& cfg = ctx.config;
        const std::uint64_t block = std::max<std::uint64_t>(alignDown(cfg.storageBlockBytes, 4 * KiB), 4 * KiB);
        const std::uint64_t chunk = std::max<std::uint64_t>(alignDown(cfg.pipelineChunkBytes, 64 * KiB), 64 * KiB);
        const std::uint64_t granule = std::max(block, chunk);
        const std::uint64_t fileBytes = std::max(alignDown(cfg.storageFileBytes, granule), granule);
        const std::string label =
            target.disk ? std::format("#{} {}", target.disk->number, target.disk->model) : toUtf8(target.directory);

        if (freeBytes(target.directory) < fileBytes + 512 * MiB) {
            logWarn(std::format("Storage: {} - not enough free space in {} for a {} test file", label,
                                toUtf8(target.directory), formatBytes(fileBytes)));
            return;
        }

        const std::wstring path =
            joinPath(target.directory, std::format(L"hwbench_{}.tmp", GetCurrentProcessId()));
        struct DeleteOnExit {
            std::wstring p;
            ~DeleteOnExit() { DeleteFileW(p.c_str()); }
        } cleanup{path};

        logInfo(std::format("Storage: {} - {} test file in {}, {} blocks, queue depth {}", label,
                            formatBytes(fileBytes), toUtf8(target.directory), formatBytes(block),
                            cfg.storageQueueDepth));

        const StorageTheoreticals theory = computeStorageTheoretical(target.disk, ctx.specs);
        const int depth = std::max(1, cfg.storageQueueDepth);
        const int iterations = std::max(1, cfg.storageIterations);
        const std::string ioShape = std::format("{} blocks, QD{}", formatBytes(block), depth);

        std::vector<io::AlignedBuffer> buffers;
        for (int i = 0; i < depth; ++i) buffers.emplace_back(block);
        io::fillRandom(buffers, GetTickCount64());

        // Pass 1 creates the file (extending writes are synchronous on NTFS, so it is not measured).
        // Pass 2 overwrites it in place: that is the measured sequential write.
        {
            io::FileHandle file = io::openUnbuffered(path, true, true);
            io::sequentialPass(file.get(), fileBytes, block, buffers, true);
            const double s = io::sequentialPass(file.get(), fileBytes, block, buffers, true);
            publish(results, {"RAM -> SSD", "Sequential write (" + ioShape + ")", label,
                              Stats::fromSamples({toGBps(static_cast<double>(fileBytes), s)}), theory.write,
                              "single pass; SSD write caches can inflate short runs"});
        }

        {
            std::vector<double> samples;
            for (int i = 0; i < iterations; ++i) {
                io::FileHandle file = io::openUnbuffered(path, false, false);
                samples.push_back(
                    toGBps(static_cast<double>(fileBytes), io::sequentialPass(file.get(), fileBytes, block, buffers, false)));
            }
            publish(results, {"SSD -> RAM", "Sequential read (" + ioShape + ")", label,
                              Stats::fromSamples(std::move(samples)), theory.read, ""});
        }

        for (auto& gpu : gpus) {
            try {
                runPipeline(ctx, path, fileBytes, chunk, label, theory, *gpu, results);
            } catch (const std::exception& e) {
                logError(std::format("SSD -> GPU {}: {}", gpuLabel(gpu->info()), e.what()));
            }
        }
    }

    void runPipeline(const Context& ctx, const std::wstring& path, std::uint64_t fileBytes, std::uint64_t chunk,
                     const std::string& diskLabel, const StorageTheoreticals& storageTheory, IGpuDevice& gpu,
                     ResultSet& results) {
        const int slots = std::max(2, ctx.config.pipelineSlots);
        const int iterations = std::max(1, ctx.config.storageIterations);
        gpu.createStaging(chunk, slots);
        struct Release {
            IGpuDevice& g;
            ~Release() { g.destroyStaging(); }
        } release{gpu};

        // Zero-copy first (disk DMA straight into the GPU's upload memory); if the driver's
        // staging memory cannot be used for unbuffered I/O, fall back to a RAM bounce buffer.
        bool bounce = false;
        std::vector<double> samples;
        for (int i = 0; i < iterations; ++i) {
            double seconds = 0.0;
            try {
                seconds = io::streamToGpu(path, fileBytes, chunk, slots, gpu, bounce);
            } catch (const io::IoError& e) {
                if (bounce || i > 0) throw;
                logInfo(std::format("{}: direct read into staging memory failed ({}); using a RAM bounce buffer",
                                    gpuLabel(gpu.info()), e.what()));
                bounce = true;
                seconds = io::streamToGpu(path, fileBytes, chunk, slots, gpu, bounce);
            }
            samples.push_back(toGBps(static_cast<double>(fileBytes), seconds));
        }

        // End-to-end limit = the slower of the SSD and the CPU -> GPU link.
        const GpuTheoreticals gpuTheory = resolveGpuTheoreticals(ctx, gpu.info());
        std::optional<Theoretical> limit = storageTheory.read;
        if (gpuTheory.hostLink && (!limit || gpuTheory.hostLink->gbps < limit->gbps)) limit = gpuTheory.hostLink;

        publish(results, {"SSD -> RAM -> GPU",
                          std::format("Streamed upload ({} chunks x{}{})", formatBytes(chunk), slots,
                                      bounce ? ", bounce" : ", direct"),
                          diskLabel + " -> " + gpuLabel(gpu.info()), Stats::fromSamples(std::move(samples)), limit,
                          "theoretical = min(SSD, CPU->GPU link)"});
    }
};

}  // namespace

std::unique_ptr<IBenchmarkModule> makeStorageModule() { return std::make_unique<StorageModule>(); }

}  // namespace hwb
