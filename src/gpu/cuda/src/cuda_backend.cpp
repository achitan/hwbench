#include "hwb/gpu/cuda/cuda_backend.h"

#include <windows.h>

#include <cstring>
#include <format>
#include <mutex>
#include <stdexcept>

#include "cuda_driver_api.h"
#include "hwb/core/scope_exit.h"
#include "hwb/core/strings.h"

namespace hwb {

namespace cu {

const DriverApi& driverApi() {
    static DriverApi api;
    static std::string error;
    static std::once_flag once;
    std::call_once(once, [] {
        // System32 only: never pick up a stray nvcuda.dll from the current directory or a USB stick.
        HMODULE lib = LoadLibraryExW(L"nvcuda.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!lib) {
            error = "nvcuda.dll not found (no NVIDIA driver installed)";
            return;
        }
#define X(member, symbol, type)                                                     \
    api.member = reinterpret_cast<type>(GetProcAddress(lib, symbol));               \
    if (!api.member) {                                                              \
        error = std::format("NVIDIA driver too old: {} missing from nvcuda.dll", symbol); \
        return;                                                                     \
    }
        HWB_CU_FUNCTIONS(X)
#undef X
        using ReleaseFn = PrimaryCtxReleaseFn;
        api.cuDevicePrimaryCtxRelease = reinterpret_cast<ReleaseFn>(GetProcAddress(lib, "cuDevicePrimaryCtxRelease_v2"));
        if (!api.cuDevicePrimaryCtxRelease)
            api.cuDevicePrimaryCtxRelease = reinterpret_cast<ReleaseFn>(GetProcAddress(lib, "cuDevicePrimaryCtxRelease"));
        if (!api.cuDevicePrimaryCtxRelease) {
            error = "NVIDIA driver too old: cuDevicePrimaryCtxRelease missing";
            return;
        }
        const CUresult r = api.cuInit(0);
        if (r != CUDA_SUCCESS) {
            error = std::format("cuInit failed (CUresult {})", r);
            if (r == CUDA_ERROR_NO_DEVICE) error = "no CUDA-capable NVIDIA GPU";
            return;
        }
        api.cuDriverGetVersion(&api.driverVersion);
        // nvcuda.dll is intentionally never unloaded: contexts live until process exit.
    });
    if (!error.empty()) throw std::runtime_error(error);
    return api;
}

}  // namespace cu

namespace {

const cu::DriverApi& api() { return cu::driverApi(); }

void check(cu::CUresult r, const char* what) {
    if (r == cu::CUDA_SUCCESS) return;
    const char* text = nullptr;
    if (api().cuGetErrorString(r, &text) != cu::CUDA_SUCCESS || !text) text = "unknown error";
    throw std::runtime_error(std::format("{} failed: {} ({})", what, text, r));
}

class CudaDevice final : public IGpuDevice {
public:
    CudaDevice(cu::CUdevice device, GpuDeviceInfo info) : device_(device), info_(std::move(info)) {
        check(api().cuDevicePrimaryCtxRetain(&context_, device_), "cuDevicePrimaryCtxRetain");
        makeCurrent();
        check(api().cuStreamCreate(&stream_, cu::STREAM_NON_BLOCKING), "cuStreamCreate");
        check(api().cuEventCreate(&start_, cu::EVENT_DEFAULT), "cuEventCreate");
        check(api().cuEventCreate(&stop_, cu::EVENT_DEFAULT), "cuEventCreate");
    }

    ~CudaDevice() override {
        makeCurrent();
        destroyStaging();
        if (start_) api().cuEventDestroy(start_);
        if (stop_) api().cuEventDestroy(stop_);
        if (stream_) api().cuStreamDestroy(stream_);
        api().cuCtxSetCurrent(nullptr);
        api().cuDevicePrimaryCtxRelease(device_);
    }

    const GpuDeviceInfo& info() const override { return info_; }

    std::vector<double> timeCopies(CopyDirection direction, std::uint64_t bytes, int iterations) override {
        makeCurrent();
        void* host = nullptr;
        cu::CUdeviceptr devA = 0;
        cu::CUdeviceptr devB = 0;
        ScopeExit cleanup([&] {
            if (host) api().cuMemFreeHost(host);
            if (devA) api().cuMemFree(devA);
            if (devB) api().cuMemFree(devB);
        });

        check(api().cuMemAlloc(&devA, bytes), "cuMemAlloc");
        if (direction == CopyDirection::DeviceToDevice) {
            check(api().cuMemAlloc(&devB, bytes), "cuMemAlloc");
        } else {
            check(api().cuMemHostAlloc(&host, bytes, cu::MEMHOSTALLOC_PORTABLE), "cuMemHostAlloc");  // pinned
            std::memset(host, 0x5A, bytes);
        }

        std::vector<double> seconds;
        for (int i = 0; i < iterations; ++i) {
            check(api().cuEventRecord(start_, stream_), "cuEventRecord");
            switch (direction) {
                case CopyDirection::HostToDevice:
                    check(api().cuMemcpyHtoDAsync(devA, host, bytes, stream_), "cuMemcpyHtoDAsync");
                    break;
                case CopyDirection::DeviceToHost:
                    check(api().cuMemcpyDtoHAsync(host, devA, bytes, stream_), "cuMemcpyDtoHAsync");
                    break;
                case CopyDirection::DeviceToDevice:
                    check(api().cuMemcpyDtoDAsync(devB, devA, bytes, stream_), "cuMemcpyDtoDAsync");
                    break;
            }
            check(api().cuEventRecord(stop_, stream_), "cuEventRecord");
            check(api().cuEventSynchronize(stop_), "cuEventSynchronize");
            float ms = 0.0f;
            check(api().cuEventElapsedTime(&ms, start_, stop_), "cuEventElapsedTime");
            seconds.push_back(static_cast<double>(ms) / 1000.0);
        }
        return seconds;
    }

    void createStaging(std::uint64_t chunkBytes, int slots) override {
        destroyStaging();
        makeCurrent();
        chunk_ = chunkBytes;
        const std::uint64_t total = chunkBytes * static_cast<std::uint64_t>(slots);
        void* host = nullptr;
        check(api().cuMemHostAlloc(&host, total, cu::MEMHOSTALLOC_PORTABLE), "cuMemHostAlloc");  // page aligned
        stagingHost_ = static_cast<std::byte*>(host);
        check(api().cuMemAlloc(&stagingDevice_, total), "cuMemAlloc");
        slotEvents_.assign(static_cast<std::size_t>(slots), nullptr);
        slotPending_.assign(static_cast<std::size_t>(slots), false);
        for (auto& e : slotEvents_) check(api().cuEventCreate(&e, cu::EVENT_DISABLE_TIMING), "cuEventCreate");
    }

    std::byte* stagingPointer(int slot) override { return stagingHost_ + static_cast<std::uint64_t>(slot) * chunk_; }

    void submitUpload(int slot, std::uint64_t bytes) override {
        waitUpload(slot);
        makeCurrent();
        const std::uint64_t offset = static_cast<std::uint64_t>(slot) * chunk_;
        check(api().cuMemcpyHtoDAsync(stagingDevice_ + offset, stagingHost_ + offset, bytes, stream_),
              "cuMemcpyHtoDAsync");
        check(api().cuEventRecord(slotEvents_[static_cast<std::size_t>(slot)], stream_), "cuEventRecord");
        slotPending_[static_cast<std::size_t>(slot)] = true;
    }

    void waitUpload(int slot) override {
        const auto s = static_cast<std::size_t>(slot);
        if (s >= slotPending_.size() || !slotPending_[s]) return;
        check(api().cuEventSynchronize(slotEvents_[s]), "cuEventSynchronize");
        slotPending_[s] = false;
    }

    void destroyStaging() override {
        if (stream_) api().cuStreamSynchronize(stream_);
        for (auto e : slotEvents_) api().cuEventDestroy(e);
        slotEvents_.clear();
        slotPending_.clear();
        if (stagingHost_) api().cuMemFreeHost(stagingHost_);
        if (stagingDevice_) api().cuMemFree(stagingDevice_);
        stagingHost_ = nullptr;
        stagingDevice_ = 0;
    }

private:
    void makeCurrent() { check(api().cuCtxSetCurrent(context_), "cuCtxSetCurrent"); }

    cu::CUdevice device_;
    GpuDeviceInfo info_;
    cu::CUcontext context_ = nullptr;
    cu::CUstream stream_ = nullptr;
    cu::CUevent start_ = nullptr;
    cu::CUevent stop_ = nullptr;

    std::byte* stagingHost_ = nullptr;
    cu::CUdeviceptr stagingDevice_ = 0;
    std::uint64_t chunk_ = 0;
    std::vector<cu::CUevent> slotEvents_;
    std::vector<bool> slotPending_;
};

class CudaBackend final : public IGpuBackend {
public:
    GpuApi api() const override { return GpuApi::CUDA; }

    std::vector<std::unique_ptr<IGpuDevice>> enumerate() override {
        const cu::DriverApi& cuda = cu::driverApi();  // throws if there is no usable NVIDIA driver
        int count = 0;
        check(cuda.cuDeviceGetCount(&count), "cuDeviceGetCount");

        std::vector<std::unique_ptr<IGpuDevice>> devices;
        for (int i = 0; i < count; ++i) {
            cu::CUdevice dev = 0;
            check(cuda.cuDeviceGet(&dev, i), "cuDeviceGet");
            char name[256] = {};
            check(cuda.cuDeviceGetName(name, sizeof(name), dev), "cuDeviceGetName");
            auto attr = [&](int which) {
                int value = 0;
                cuda.cuDeviceGetAttribute(&value, which, dev);
                return value;
            };

            GpuDeviceInfo info;
            info.name = trim(name);
            info.api = GpuApi::CUDA;
            info.vendorId = 0x10DE;
            info.pciBus = static_cast<std::uint32_t>(attr(cu::ATTR_PCI_BUS_ID));
            info.integrated = attr(cu::ATTR_INTEGRATED) != 0;
            std::size_t totalMem = 0;
            if (cuda.cuDeviceTotalMem(&totalMem, dev) == cu::CUDA_SUCCESS) info.dedicatedVramBytes = totalMem;

            const int memClockKHz = attr(cu::ATTR_MEMORY_CLOCK_RATE);
            const int busWidthBits = attr(cu::ATTR_GLOBAL_MEMORY_BUS_WIDTH);
            if (memClockKHz > 0 && busWidthBits > 0) {
                // The driver reports the memory clock such that data rate per pin = 2 x clock.
                const double gbpsPerPin = 2.0 * memClockKHz / 1e6;
                info.vramFromApi = Theoretical{gbpsPerPin * busWidthBits / 8.0,
                                               std::format("CUDA driver: {}-bit bus @ {:.1f} Gbps/pin", busWidthBits,
                                                           gbpsPerPin)};
            }
            devices.push_back(std::make_unique<CudaDevice>(dev, std::move(info)));
        }
        return devices;
    }
};

}  // namespace

std::unique_ptr<IGpuBackend> createCudaBackend() { return std::make_unique<CudaBackend>(); }

}  // namespace hwb
