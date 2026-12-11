// Developer check: verifies the hand-written CUDA driver API declarations in
// src/gpu/cuda/src/cuda_driver_api.h against a real cuda.h. Not part of the build.
//
// Needs a CUDA Toolkit. From a "Developer PowerShell for VS":
//   cl /std:c++20 /nologo /c /I "$env:CUDA_PATH\include" /I src\gpu\cuda\src tools\check_cuda_abi.cpp
// It only has to compile: every check is a static_assert. Exported symbol names are
// checked by comparing against the names cuda.h's versioning macros map to.

// Our header first: cuda.h defines macros (cuMemAlloc -> cuMemAlloc_v2, ...) that would
// otherwise rename the DriverApi members.
#include "cuda_driver_api.h"

#include <cuda.h>

#include <cstddef>
#include <cstring>
#include <tuple>
#include <type_traits>
#include <utility>

// Inside hwb::cu so the unqualified type names in HWB_CU_FUNCTIONS resolve to OUR declarations.
namespace hwb::cu::abi_check {

template <class>
struct Fn;
template <class R, class... A>
struct Fn<R (*)(A...)> {
    using Ret = R;
    using Args = std::tuple<A...>;
};

template <class Ours, class Theirs, std::size_t... I>
constexpr bool sameParams(std::index_sequence<I...>) {
    return ((sizeof(std::tuple_element_t<I, Ours>) == sizeof(std::tuple_element_t<I, Theirs>) &&
             std::is_pointer_v<std::tuple_element_t<I, Ours>> == std::is_pointer_v<std::tuple_element_t<I, Theirs>>) &&
            ...);
}

// Same arity, and every parameter / the return type has the same size and pointer-ness
// (our CUresult / attribute ids are plain ints where cuda.h uses int-sized enums).
template <class Ours, class Theirs>
constexpr bool compatible() {
    using O = Fn<Ours>;
    using T = Fn<Theirs>;
    constexpr std::size_t n = std::tuple_size_v<typename O::Args>;
    if constexpr (n != std::tuple_size_v<typename T::Args>) {
        return false;
    } else {
        return sizeof(typename O::Ret) == sizeof(typename T::Ret) &&
               sameParams<typename O::Args, typename T::Args>(std::make_index_sequence<n>{});
    }
}

constexpr bool equal(const char* a, const char* b) {
    while (*a && *a == *b) ++a, ++b;
    return *a == *b;
}

// True if `ours` is an older version of `theirs`, e.g. "cuEventElapsedTime" vs "cuEventElapsedTime_v2".
// Allowed on purpose (older drivers only export the original); the signature is still checked.
constexpr bool olderVersionOf(const char* ours, const char* theirs) {
    while (*ours && *ours == *theirs) ++ours, ++theirs;
    return *ours == '\0' && theirs[0] == '_' && theirs[1] == 'v';
}

#define HWB_STR2(x) #x
#define HWB_STR(x) HWB_STR2(x)

// For each entry: our pointer type must match cuda.h's prototype, and the symbol we
// GetProcAddress must be the one cuda.h's macros resolve the API name to.
#define X(member, symbol, type)                                                                         \
    static_assert(compatible<type, decltype(&::member)>(),                       \
                  "signature mismatch: " #member);                                                       \
    static_assert(equal(symbol, HWB_STR(member)) || olderVersionOf(symbol, HWB_STR(member)),           \
                  "exported symbol mismatch: " #member " -> " symbol);
HWB_CU_FUNCTIONS(X)
#undef X

static_assert(compatible<hwb::cu::PrimaryCtxReleaseFn, decltype(&::cuDevicePrimaryCtxRelease)>());

static_assert(sizeof(hwb::cu::CUdeviceptr) == sizeof(::CUdeviceptr));
static_assert(sizeof(hwb::cu::CUdevice) == sizeof(::CUdevice));
static_assert(sizeof(hwb::cu::CUresult) == sizeof(::CUresult));
static_assert(hwb::cu::CUDA_SUCCESS == ::CUDA_SUCCESS);
static_assert(hwb::cu::CUDA_ERROR_NO_DEVICE == ::CUDA_ERROR_NO_DEVICE);
static_assert(hwb::cu::ATTR_INTEGRATED == ::CU_DEVICE_ATTRIBUTE_INTEGRATED);
static_assert(hwb::cu::ATTR_PCI_BUS_ID == ::CU_DEVICE_ATTRIBUTE_PCI_BUS_ID);
static_assert(hwb::cu::ATTR_MEMORY_CLOCK_RATE == ::CU_DEVICE_ATTRIBUTE_MEMORY_CLOCK_RATE);
static_assert(hwb::cu::ATTR_GLOBAL_MEMORY_BUS_WIDTH == ::CU_DEVICE_ATTRIBUTE_GLOBAL_MEMORY_BUS_WIDTH);
static_assert(hwb::cu::STREAM_NON_BLOCKING == ::CU_STREAM_NON_BLOCKING);
static_assert(hwb::cu::EVENT_DEFAULT == ::CU_EVENT_DEFAULT);
static_assert(hwb::cu::EVENT_DISABLE_TIMING == ::CU_EVENT_DISABLE_TIMING);
static_assert(hwb::cu::MEMHOSTALLOC_PORTABLE == CU_MEMHOSTALLOC_PORTABLE);

}  // namespace hwb::cu::abi_check
