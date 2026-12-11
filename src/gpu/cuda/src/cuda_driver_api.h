#pragma once

// Minimal declarations of the CUDA *driver* API (nvcuda.dll), which every NVIDIA
// graphics driver installs. Declaring the few types and entry points we use here,
// and resolving them at runtime, means:
//   - no CUDA Toolkit is needed to build or to run hwbench;
//   - no minimum driver version is imposed by a bundled CUDA runtime: CUDA works on
//     whatever GPUs the installed driver supports (down to Fermi with driver R390).
//
// The types and signatures below match cuda.h (CUDA 3.2+ ABI, the "_v2" entry points).
// tools/check_cuda_abi.cpp verifies them against a real cuda.h.
//
// Where a newer header maps a name to a newer version (CUDA 12.8+: cuEventElapsedTime ->
// cuEventElapsedTime_v2) we deliberately keep the original export: it has the same
// signature and is the only one old drivers provide.

#include <cstddef>
#include <type_traits>

namespace hwb::cu {

using CUresult = int;  // CUDA_SUCCESS == 0
using CUdevice = int;
using CUdeviceptr = unsigned long long;
using CUcontext = struct CUctx_st*;
using CUstream = struct CUstream_st*;
using CUevent = struct CUevent_st*;

inline constexpr CUresult CUDA_SUCCESS = 0;
inline constexpr CUresult CUDA_ERROR_NO_DEVICE = 100;

// CUdevice_attribute values (stable since they were introduced)
inline constexpr int ATTR_INTEGRATED = 18;
inline constexpr int ATTR_PCI_BUS_ID = 33;
inline constexpr int ATTR_MEMORY_CLOCK_RATE = 36;      // kHz
inline constexpr int ATTR_GLOBAL_MEMORY_BUS_WIDTH = 37;  // bits

inline constexpr unsigned STREAM_NON_BLOCKING = 0x1;
inline constexpr unsigned EVENT_DEFAULT = 0x0;
inline constexpr unsigned EVENT_DISABLE_TIMING = 0x2;
inline constexpr unsigned MEMHOSTALLOC_PORTABLE = 0x1;

#define HWB_CUDAAPI __stdcall

// name in this table, exported symbol name, signature
#define HWB_CU_FUNCTIONS(X)                                                                                \
    X(cuInit, "cuInit", CUresult(HWB_CUDAAPI*)(unsigned))                                                  \
    X(cuDriverGetVersion, "cuDriverGetVersion", CUresult(HWB_CUDAAPI*)(int*))                              \
    X(cuGetErrorString, "cuGetErrorString", CUresult(HWB_CUDAAPI*)(CUresult, const char**))                \
    X(cuDeviceGetCount, "cuDeviceGetCount", CUresult(HWB_CUDAAPI*)(int*))                                  \
    X(cuDeviceGet, "cuDeviceGet", CUresult(HWB_CUDAAPI*)(CUdevice*, int))                                  \
    X(cuDeviceGetName, "cuDeviceGetName", CUresult(HWB_CUDAAPI*)(char*, int, CUdevice))                    \
    X(cuDeviceGetAttribute, "cuDeviceGetAttribute", CUresult(HWB_CUDAAPI*)(int*, int, CUdevice))           \
    X(cuDeviceTotalMem, "cuDeviceTotalMem_v2", CUresult(HWB_CUDAAPI*)(std::size_t*, CUdevice))             \
    X(cuDevicePrimaryCtxRetain, "cuDevicePrimaryCtxRetain", CUresult(HWB_CUDAAPI*)(CUcontext*, CUdevice))  \
    X(cuCtxSetCurrent, "cuCtxSetCurrent", CUresult(HWB_CUDAAPI*)(CUcontext))                               \
    X(cuMemAlloc, "cuMemAlloc_v2", CUresult(HWB_CUDAAPI*)(CUdeviceptr*, std::size_t))                      \
    X(cuMemFree, "cuMemFree_v2", CUresult(HWB_CUDAAPI*)(CUdeviceptr))                                      \
    X(cuMemHostAlloc, "cuMemHostAlloc", CUresult(HWB_CUDAAPI*)(void**, std::size_t, unsigned))             \
    X(cuMemFreeHost, "cuMemFreeHost", CUresult(HWB_CUDAAPI*)(void*))                                       \
    X(cuMemcpyHtoDAsync, "cuMemcpyHtoDAsync_v2",                                                           \
      CUresult(HWB_CUDAAPI*)(CUdeviceptr, const void*, std::size_t, CUstream))                             \
    X(cuMemcpyDtoHAsync, "cuMemcpyDtoHAsync_v2",                                                           \
      CUresult(HWB_CUDAAPI*)(void*, CUdeviceptr, std::size_t, CUstream))                                   \
    X(cuMemcpyDtoDAsync, "cuMemcpyDtoDAsync_v2",                                                           \
      CUresult(HWB_CUDAAPI*)(CUdeviceptr, CUdeviceptr, std::size_t, CUstream))                             \
    X(cuStreamCreate, "cuStreamCreate", CUresult(HWB_CUDAAPI*)(CUstream*, unsigned))                       \
    X(cuStreamDestroy, "cuStreamDestroy_v2", CUresult(HWB_CUDAAPI*)(CUstream))                             \
    X(cuStreamSynchronize, "cuStreamSynchronize", CUresult(HWB_CUDAAPI*)(CUstream))                        \
    X(cuEventCreate, "cuEventCreate", CUresult(HWB_CUDAAPI*)(CUevent*, unsigned))                          \
    X(cuEventDestroy, "cuEventDestroy_v2", CUresult(HWB_CUDAAPI*)(CUevent))                                \
    X(cuEventRecord, "cuEventRecord", CUresult(HWB_CUDAAPI*)(CUevent, CUstream))                           \
    X(cuEventSynchronize, "cuEventSynchronize", CUresult(HWB_CUDAAPI*)(CUevent))                           \
    X(cuEventElapsedTime, "cuEventElapsedTime", CUresult(HWB_CUDAAPI*)(float*, CUevent, CUevent))

// cuDevicePrimaryCtxRelease was renamed to _v2 in CUDA 11; old drivers only export the original.
using PrimaryCtxReleaseFn = CUresult(HWB_CUDAAPI*)(CUdevice);

struct DriverApi {
#define X(member, symbol, type) std::type_identity_t<type> member = nullptr;
    HWB_CU_FUNCTIONS(X)
#undef X
    PrimaryCtxReleaseFn cuDevicePrimaryCtxRelease = nullptr;
    int driverVersion = 0;  // e.g. 13000 = CUDA 13.0
};

// Loads nvcuda.dll once and calls cuInit. Throws std::runtime_error when no NVIDIA driver
// is installed or the driver is too old to provide the entry points above.
const DriverApi& driverApi();

}  // namespace hwb::cu
