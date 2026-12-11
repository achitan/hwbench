#include "hwb/gpu/cuda/cuda_backend.h"

#include <cuda_runtime_api.h>

#include <cstring>
#include <format>
#include <stdexcept>

#include "hwb/core/scope_exit.h"
#include "hwb/core/strings.h"

namespace hwb {
namespace {

void check(cudaError_t err, const char* what) {
    if (err != cudaSuccess) throw std::runtime_error(std::format("{} failed: {}", what, cudaGetErrorString(err)));
}

class CudaDevice final : public IGpuDevice {
public:
    CudaDevice(int ordinal, GpuDeviceInfo info) : ordinal_(ordinal), info_(std::move(info)) {
        check(cudaSetDevice(ordinal_), "cudaSetDevice");
        check(cudaStreamCreateWithFlags(&stream_, cudaStreamNonBlocking), "cudaStreamCreate");
        check(cudaEventCreate(&start_), "cudaEventCreate");
        check(cudaEventCreate(&stop_), "cudaEventCreate");
    }

    ~CudaDevice() override {
        cudaSetDevice(ordinal_);
        destroyStaging();
        cudaEventDestroy(start_);
        cudaEventDestroy(stop_);
        cudaStreamDestroy(stream_);
    }

    const GpuDeviceInfo& info() const override { return info_; }

    std::vector<double> timeCopies(CopyDirection direction, std::uint64_t bytes, int iterations) override {
        check(cudaSetDevice(ordinal_), "cudaSetDevice");
        void* host = nullptr;
        void* devA = nullptr;
        void* devB = nullptr;
        ScopeExit cleanup([&] {
            if (host) cudaFreeHost(host);
            if (devA) cudaFree(devA);
            if (devB) cudaFree(devB);
        });

        check(cudaMalloc(&devA, bytes), "cudaMalloc");
        void* src = nullptr;
        void* dst = nullptr;
        cudaMemcpyKind kind = cudaMemcpyDefault;
        switch (direction) {
            case CopyDirection::HostToDevice:
                check(cudaMallocHost(&host, bytes), "cudaMallocHost");
                std::memset(host, 0x5A, bytes);
                src = host, dst = devA, kind = cudaMemcpyHostToDevice;
                break;
            case CopyDirection::DeviceToHost:
                check(cudaMallocHost(&host, bytes), "cudaMallocHost");
                src = devA, dst = host, kind = cudaMemcpyDeviceToHost;
                break;
            case CopyDirection::DeviceToDevice:
                check(cudaMalloc(&devB, bytes), "cudaMalloc");
                src = devA, dst = devB, kind = cudaMemcpyDeviceToDevice;
                break;
        }

        std::vector<double> seconds;
        for (int i = 0; i < iterations; ++i) {
            check(cudaEventRecord(start_, stream_), "cudaEventRecord");
            check(cudaMemcpyAsync(dst, src, bytes, kind, stream_), "cudaMemcpyAsync");
            check(cudaEventRecord(stop_, stream_), "cudaEventRecord");
            check(cudaEventSynchronize(stop_), "cudaEventSynchronize");
            float ms = 0.0f;
            check(cudaEventElapsedTime(&ms, start_, stop_), "cudaEventElapsedTime");
            seconds.push_back(static_cast<double>(ms) / 1000.0);
        }
        return seconds;
    }

    void createStaging(std::uint64_t chunkBytes, int slots) override {
        destroyStaging();
        check(cudaSetDevice(ordinal_), "cudaSetDevice");
        chunk_ = chunkBytes;
        const std::uint64_t total = chunkBytes * static_cast<std::uint64_t>(slots);
        check(cudaHostAlloc(reinterpret_cast<void**>(&stagingHost_), total, cudaHostAllocDefault), "cudaHostAlloc");
        check(cudaMalloc(&stagingDevice_, total), "cudaMalloc");
        slotEvents_.resize(static_cast<std::size_t>(slots), nullptr);
        slotPending_.assign(static_cast<std::size_t>(slots), false);
        for (auto& e : slotEvents_) check(cudaEventCreateWithFlags(&e, cudaEventDisableTiming), "cudaEventCreate");
    }

    std::byte* stagingPointer(int slot) override {
        return stagingHost_ + static_cast<std::uint64_t>(slot) * chunk_;  // cudaHostAlloc is page aligned
    }

    void submitUpload(int slot, std::uint64_t bytes) override {
        waitUpload(slot);
        const std::uint64_t offset = static_cast<std::uint64_t>(slot) * chunk_;
        check(cudaMemcpyAsync(static_cast<std::byte*>(stagingDevice_) + offset, stagingHost_ + offset, bytes,
                              cudaMemcpyHostToDevice, stream_),
              "cudaMemcpyAsync");
        check(cudaEventRecord(slotEvents_[static_cast<std::size_t>(slot)], stream_), "cudaEventRecord");
        slotPending_[static_cast<std::size_t>(slot)] = true;
    }

    void waitUpload(int slot) override {
        const auto s = static_cast<std::size_t>(slot);
        if (s >= slotPending_.size() || !slotPending_[s]) return;
        check(cudaEventSynchronize(slotEvents_[s]), "cudaEventSynchronize");
        slotPending_[s] = false;
    }

    void destroyStaging() override {
        if (stream_) cudaStreamSynchronize(stream_);
        for (auto e : slotEvents_) cudaEventDestroy(e);
        slotEvents_.clear();
        slotPending_.clear();
        if (stagingHost_) cudaFreeHost(stagingHost_);
        if (stagingDevice_) cudaFree(stagingDevice_);
        stagingHost_ = nullptr;
        stagingDevice_ = nullptr;
    }

private:
    int ordinal_;
    GpuDeviceInfo info_;
    cudaStream_t stream_ = nullptr;
    cudaEvent_t start_ = nullptr;
    cudaEvent_t stop_ = nullptr;

    std::byte* stagingHost_ = nullptr;
    void* stagingDevice_ = nullptr;
    std::uint64_t chunk_ = 0;
    std::vector<cudaEvent_t> slotEvents_;
    std::vector<bool> slotPending_;
};

class CudaBackend final : public IGpuBackend {
public:
    GpuApi api() const override { return GpuApi::CUDA; }

    std::vector<std::unique_ptr<IGpuDevice>> enumerate() override {
        int count = 0;
        const cudaError_t err = cudaGetDeviceCount(&count);
        if (err == cudaErrorNoDevice) return {};
        check(err, "cudaGetDeviceCount");

        std::vector<std::unique_ptr<IGpuDevice>> devices;
        for (int i = 0; i < count; ++i) {
            cudaDeviceProp prop{};
            check(cudaGetDeviceProperties(&prop, i), "cudaGetDeviceProperties");

            GpuDeviceInfo info;
            info.name = trim(prop.name);
            info.api = GpuApi::CUDA;
            info.vendorId = 0x10DE;
            info.pciBus = static_cast<std::uint32_t>(prop.pciBusID);
            info.integrated = prop.integrated != 0;
            info.dedicatedVramBytes = prop.totalGlobalMem;

            int memClockKHz = 0;
            int busWidthBits = 0;
            cudaDeviceGetAttribute(&memClockKHz, cudaDevAttrMemoryClockRate, i);
            cudaDeviceGetAttribute(&busWidthBits, cudaDevAttrGlobalMemoryBusWidth, i);
            if (memClockKHz > 0 && busWidthBits > 0) {
                // CUDA reports the memory clock such that data rate per pin = 2 x clock (DDR signalling).
                const double gbpsPerPin = 2.0 * memClockKHz / 1e6;
                info.vramFromApi = Theoretical{gbpsPerPin * busWidthBits / 8.0,
                                               std::format("CUDA: {}-bit bus @ {:.1f} Gbps/pin", busWidthBits, gbpsPerPin)};
            }
            devices.push_back(std::make_unique<CudaDevice>(i, std::move(info)));
        }
        return devices;
    }
};

}  // namespace

std::unique_ptr<IGpuBackend> createCudaBackend() { return std::make_unique<CudaBackend>(); }

}  // namespace hwb
