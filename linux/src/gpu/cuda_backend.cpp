// CUDA through the driver API in libcuda.so.1 (installed with the NVIDIA driver).
// Only functions that exist since CUDA 4.x are used, so legacy drivers such as
// 390.xx (the last one for Fermi GPUs like the GTX 560M) work too.

#include "gpu_device.h"

#include "common/strings.h"

#include <algorithm>
#include <dlfcn.h>

namespace hwbl {

namespace {

using CUresult = int;
using CUdevice = int;
using CUdeviceptr = unsigned long long;
using CUcontext = struct CUctx_st*;
using CUstream = struct CUstream_st*;
using CUevent = struct CUevent_st*;

constexpr int kAttrMemoryClockKHz = 36;
constexpr int kAttrMemoryBusWidth = 37;
constexpr int kAttrComputeMajor = 75;
constexpr int kAttrComputeMinor = 76;

struct CudaApi {
    void* lib = nullptr;
    CUresult (*cuInit)(unsigned) = nullptr;
    CUresult (*cuDriverGetVersion)(int*) = nullptr;
    CUresult (*cuDeviceGetCount)(int*) = nullptr;
    CUresult (*cuDeviceGet)(CUdevice*, int) = nullptr;
    CUresult (*cuDeviceGetName)(char*, int, CUdevice) = nullptr;
    CUresult (*cuDeviceTotalMem)(std::size_t*, CUdevice) = nullptr;
    CUresult (*cuDeviceGetAttribute)(int*, int, CUdevice) = nullptr;
    CUresult (*cuDeviceGetPCIBusId)(char*, int, CUdevice) = nullptr;
    CUresult (*cuCtxCreate)(CUcontext*, unsigned, CUdevice) = nullptr;
    CUresult (*cuCtxDestroy)(CUcontext) = nullptr;
    CUresult (*cuCtxPushCurrent)(CUcontext) = nullptr;
    CUresult (*cuCtxPopCurrent)(CUcontext*) = nullptr;
    CUresult (*cuMemAlloc)(CUdeviceptr*, std::size_t) = nullptr;
    CUresult (*cuMemFree)(CUdeviceptr) = nullptr;
    CUresult (*cuMemHostAlloc)(void**, std::size_t, unsigned) = nullptr;
    CUresult (*cuMemFreeHost)(void*) = nullptr;
    CUresult (*cuMemcpyHtoDAsync)(CUdeviceptr, const void*, std::size_t, CUstream) = nullptr;
    CUresult (*cuMemcpyDtoHAsync)(void*, CUdeviceptr, std::size_t, CUstream) = nullptr;
    CUresult (*cuMemcpyDtoDAsync)(CUdeviceptr, CUdeviceptr, std::size_t, CUstream) = nullptr;
    CUresult (*cuStreamCreate)(CUstream*, unsigned) = nullptr;
    CUresult (*cuStreamDestroy)(CUstream) = nullptr;
    CUresult (*cuStreamSynchronize)(CUstream) = nullptr;
    CUresult (*cuEventCreate)(CUevent*, unsigned) = nullptr;
    CUresult (*cuEventDestroy)(CUevent) = nullptr;
    CUresult (*cuEventRecord)(CUevent, CUstream) = nullptr;
    CUresult (*cuEventSynchronize)(CUevent) = nullptr;
    CUresult (*cuEventElapsedTime)(float*, CUevent, CUevent) = nullptr;
    CUresult (*cuGetErrorString)(CUresult, const char**) = nullptr;  // CUDA 6.0+, optional

    template <typename F>
    bool bind(F& fn, const char* name, const char* fallback = nullptr) {
        void* p = ::dlsym(lib, name);
        if (!p && fallback) p = ::dlsym(lib, fallback);
        fn = reinterpret_cast<F>(p);
        return p != nullptr;
    }

    bool load(std::string& error) {
        lib = ::dlopen("libcuda.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!lib) {
            error = "libcuda.so.1 not found (no NVIDIA proprietary driver)";
            return false;
        }
        bool ok = bind(cuInit, "cuInit") && bind(cuDriverGetVersion, "cuDriverGetVersion") &&
                  bind(cuDeviceGetCount, "cuDeviceGetCount") && bind(cuDeviceGet, "cuDeviceGet") &&
                  bind(cuDeviceGetName, "cuDeviceGetName") && bind(cuDeviceTotalMem, "cuDeviceTotalMem_v2") &&
                  bind(cuDeviceGetAttribute, "cuDeviceGetAttribute") &&
                  bind(cuCtxCreate, "cuCtxCreate_v2") && bind(cuCtxDestroy, "cuCtxDestroy_v2", "cuCtxDestroy") &&
                  bind(cuCtxPushCurrent, "cuCtxPushCurrent_v2", "cuCtxPushCurrent") &&
                  bind(cuCtxPopCurrent, "cuCtxPopCurrent_v2", "cuCtxPopCurrent") &&
                  bind(cuMemAlloc, "cuMemAlloc_v2") && bind(cuMemFree, "cuMemFree_v2") &&
                  bind(cuMemHostAlloc, "cuMemHostAlloc") && bind(cuMemFreeHost, "cuMemFreeHost") &&
                  bind(cuMemcpyHtoDAsync, "cuMemcpyHtoDAsync_v2") && bind(cuMemcpyDtoHAsync, "cuMemcpyDtoHAsync_v2") &&
                  bind(cuMemcpyDtoDAsync, "cuMemcpyDtoDAsync_v2") && bind(cuStreamCreate, "cuStreamCreate") &&
                  bind(cuStreamDestroy, "cuStreamDestroy_v2", "cuStreamDestroy") &&
                  bind(cuStreamSynchronize, "cuStreamSynchronize") && bind(cuEventCreate, "cuEventCreate") &&
                  bind(cuEventDestroy, "cuEventDestroy_v2", "cuEventDestroy") && bind(cuEventRecord, "cuEventRecord") &&
                  bind(cuEventSynchronize, "cuEventSynchronize") && bind(cuEventElapsedTime, "cuEventElapsedTime");
        bind(cuDeviceGetPCIBusId, "cuDeviceGetPCIBusId");
        bind(cuGetErrorString, "cuGetErrorString");
        if (!ok) error = "libcuda.so.1 lacks a required driver API function";
        return ok;
    }

    std::string describe(CUresult r) const {
        const char* text = nullptr;
        if (cuGetErrorString && cuGetErrorString(r, &text) == 0 && text) return strf("%s (CUDA error %d)", text, r);
        return strf("CUDA error %d", r);
    }
};

CudaApi& api() {
    static CudaApi instance;
    return instance;
}

class CudaDevice final : public IGpuDevice {
public:
    CudaDevice(CUdevice dev, GpuDeviceInfo info) : dev_(dev), info_(std::move(info)) {}

    ~CudaDevice() override {
        endStream();
        if (ctx_) api().cuCtxDestroy(ctx_);
    }

    bool init(std::string& error) {
        CUresult r = api().cuCtxCreate(&ctx_, 0, dev_);
        if (r != 0) {
            error = "cuCtxCreate: " + api().describe(r);
            return false;
        }
        CUcontext popped = nullptr;
        api().cuCtxPopCurrent(&popped);
        return true;
    }

    const GpuDeviceInfo& info() const override { return info_; }

    std::vector<double> timeCopies(CopyKind kind, std::size_t bytes, int iterations, std::string& error) override {
        Current cur(ctx_);
        std::vector<double> out;
        CUdeviceptr a = 0, b = 0;
        void* host = nullptr;
        CUstream stream = nullptr;
        CUevent e0 = nullptr, e1 = nullptr;
        auto& cu = api();
        CUresult r = cu.cuMemAlloc(&a, bytes);
        if (r == 0 && kind == CopyKind::DeviceToDevice) r = cu.cuMemAlloc(&b, bytes);
        if (r == 0 && kind != CopyKind::DeviceToDevice) r = cu.cuMemHostAlloc(&host, bytes, 0);
        if (r == 0) r = cu.cuStreamCreate(&stream, 0);
        if (r == 0) r = cu.cuEventCreate(&e0, 0);
        if (r == 0) r = cu.cuEventCreate(&e1, 0);
        if (r == 0 && host) std::fill_n(static_cast<unsigned char*>(host), bytes, static_cast<unsigned char>(0x5A));
        for (int i = -1; r == 0 && i < iterations; ++i) {  // i == -1: warm-up
            cu.cuEventRecord(e0, stream);
            if (kind == CopyKind::HostToDevice) r = cu.cuMemcpyHtoDAsync(a, host, bytes, stream);
            else if (kind == CopyKind::DeviceToHost) r = cu.cuMemcpyDtoHAsync(host, a, bytes, stream);
            else r = cu.cuMemcpyDtoDAsync(b, a, bytes, stream);
            if (r != 0) break;
            cu.cuEventRecord(e1, stream);
            r = cu.cuEventSynchronize(e1);
            float ms = 0;
            if (r == 0) r = cu.cuEventElapsedTime(&ms, e0, e1);
            if (r == 0 && i >= 0) out.push_back(ms / 1000.0);
        }
        if (r != 0) {
            error = api().describe(r);
            out.clear();
        }
        if (e1) cu.cuEventDestroy(e1);
        if (e0) cu.cuEventDestroy(e0);
        if (stream) cu.cuStreamDestroy(stream);
        if (host) cu.cuMemFreeHost(host);
        if (b) cu.cuMemFree(b);
        if (a) cu.cuMemFree(a);
        return out;
    }

    bool beginStream(std::size_t chunkBytes, int slots, std::string& error) override {
        Current cur(ctx_);
        auto& cu = api();
        chunk_ = chunkBytes;
        CUresult r = cu.cuMemAlloc(&streamDevice_, chunkBytes * static_cast<std::size_t>(slots));
        if (r == 0) r = cu.cuStreamCreate(&stream_, 0);
        for (int i = 0; r == 0 && i < slots; ++i) {
            Slot s;
            r = cu.cuMemHostAlloc(&s.host, chunkBytes, 0);
            if (r == 0) r = cu.cuEventCreate(&s.done, 0);
            slots_.push_back(s);
        }
        if (r != 0) {
            error = api().describe(r);
            endStream();
            return false;
        }
        return true;
    }

    void* slotHostBuffer(int slot) override { return slots_[static_cast<std::size_t>(slot)].host; }

    void uploadSlot(int slot, std::size_t bytes) override {
        Current cur(ctx_);
        Slot& s = slots_[static_cast<std::size_t>(slot)];
        api().cuMemcpyHtoDAsync(streamDevice_ + chunk_ * static_cast<std::size_t>(slot), s.host, bytes, stream_);
        api().cuEventRecord(s.done, stream_);
        s.pending = true;
    }

    void waitSlot(int slot) override {
        Slot& s = slots_[static_cast<std::size_t>(slot)];
        if (!s.pending) return;
        Current cur(ctx_);
        api().cuEventSynchronize(s.done);
        s.pending = false;
    }

    void endStream() override {
        if (slots_.empty() && !streamDevice_ && !stream_) return;
        Current cur(ctx_);
        auto& cu = api();
        if (stream_) cu.cuStreamSynchronize(stream_);
        for (Slot& s : slots_) {
            if (s.done) cu.cuEventDestroy(s.done);
            if (s.host) cu.cuMemFreeHost(s.host);
        }
        slots_.clear();
        if (stream_) cu.cuStreamDestroy(stream_);
        if (streamDevice_) cu.cuMemFree(streamDevice_);
        stream_ = nullptr;
        streamDevice_ = 0;
    }

private:
    // Makes the device's context current on this thread for one scope.
    struct Current {
        explicit Current(CUcontext c) { api().cuCtxPushCurrent(c); }
        ~Current() {
            CUcontext popped = nullptr;
            api().cuCtxPopCurrent(&popped);
        }
    };

    struct Slot {
        void* host = nullptr;
        CUevent done = nullptr;
        bool pending = false;
    };

    CUdevice dev_;
    CUcontext ctx_ = nullptr;
    GpuDeviceInfo info_;
    std::size_t chunk_ = 0;
    CUdeviceptr streamDevice_ = 0;
    CUstream stream_ = nullptr;
    std::vector<Slot> slots_;
};

class CudaBackend final : public IGpuBackend {
public:
    std::string name() const override { return "CUDA"; }

    std::vector<std::unique_ptr<IGpuDevice>> enumerate(std::string& error) override {
        std::vector<std::unique_ptr<IGpuDevice>> out;
        auto& cu = api();
        if (!cu.lib && !cu.load(error)) return out;
        CUresult r = cu.cuInit(0);
        if (r != 0) {
            error = "cuInit: " + cu.describe(r);
            return out;
        }
        int driver = 0, count = 0;
        cu.cuDriverGetVersion(&driver);
        cu.cuDeviceGetCount(&count);
        for (int i = 0; i < count; ++i) {
            CUdevice dev = 0;
            if (cu.cuDeviceGet(&dev, i) != 0) continue;
            GpuDeviceInfo info;
            info.api = "CUDA";
            info.pciVendor = 0x10DE;
            info.hostMemory = "pinned host memory";
            char name[256] = {};
            cu.cuDeviceGetName(name, sizeof(name) - 1, dev);
            info.name = name;
            std::size_t total = 0;
            if (cu.cuDeviceTotalMem(&total, dev) == 0) info.vramBytes = total;
            if (cu.cuDeviceGetPCIBusId) {
                char bus[32] = {};
                if (cu.cuDeviceGetPCIBusId(bus, sizeof(bus) - 1, dev) == 0) info.pciAddress = toLower(bus);
            }
            int clockKHz = 0, busBits = 0, major = 0, minor = 0;
            cu.cuDeviceGetAttribute(&clockKHz, kAttrMemoryClockKHz, dev);
            cu.cuDeviceGetAttribute(&busBits, kAttrMemoryBusWidth, dev);
            cu.cuDeviceGetAttribute(&major, kAttrComputeMajor, dev);
            cu.cuDeviceGetAttribute(&minor, kAttrComputeMinor, dev);
            if (clockKHz > 0 && busBits > 0) {
                // Double data rate: two transfers per reported memory clock.
                info.vramGBpsFromDriver = 2.0 * clockKHz * 1e3 * busBits / 8.0 / 1e9;
                info.vramSourceFromDriver = strf("%d MHz x 2 x %d-bit bus (CUDA)", clockKHz / 1000, busBits);
            }
            info.detail = strf("compute %d.%d, CUDA driver API %d.%d", major, minor, driver / 1000, driver % 1000 / 10);
            auto device = std::make_unique<CudaDevice>(dev, info);
            std::string err;
            if (!device->init(err)) {
                error = info.name + ": " + err;
                continue;
            }
            out.push_back(std::move(device));
        }
        if (out.empty() && error.empty()) error = "no CUDA devices";
        return out;
    }
};

}  // namespace

std::unique_ptr<IGpuBackend> createCudaBackend() { return std::make_unique<CudaBackend>(); }

}  // namespace hwbl
