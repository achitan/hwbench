cmake_minimum_required(VERSION 3.24)
project(hwbench VERSION 0.1.0 LANGUAGES CXX)

# ---------------------------------------------------------------------------
# hwbench - modular hardware throughput benchmark
#
# Module layout (each one is its own static library):
#   hwb_core       units, stats, results, logging, json, config
#   hwb_sysinfo    CPU topology, SMBIOS memory, PCIe links, disks/volumes
#   hwb_specs      spec database (specs.json) + theoretical maximum helpers
#   hwb_framework  benchmark module interface + context
#   hwb_report     console output
#   hwb_memory     CPU <-> RAM benchmark module
#   hwb_gpu_api    GPU backend interface (IGpuBackend / IGpuDevice)
#   hwb_gpu_d3d12  Direct3D 12 backend   (all vendors)
#   hwb_gpu_cuda   CUDA backend          (NVIDIA, optional)
#   hwb_gpu_vulkan Vulkan backend        (all vendors, optional)
#   hwb_gpu        backend registry + GPU benchmark module
#   hwb_storage    SSD <-> RAM and SSD -> RAM -> GPU benchmark module
#   hwbench        the executable
# ---------------------------------------------------------------------------

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT WIN32)
  message(FATAL_ERROR "hwbench currently targets Windows only.")
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "hwbench must be built for x64.")
endif()

option(HWBENCH_ENABLE_D3D12  "Build the Direct3D 12 GPU backend"                     ON)
option(HWBENCH_ENABLE_CUDA   "Build the CUDA GPU backend (driver API, no toolkit needed)" ON)
option(HWBENCH_ENABLE_VULKAN "Build the Vulkan GPU backend if the Vulkan SDK is found" ON)

# Static C/C++ runtime: hwbench.exe must run on any Windows 10+ machine without the
# Visual C++ Redistributable (portable USB kit, see tools/make-kit.ps1).
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
if(MSVC)
  add_compile_options(/W4 /permissive- /utf-8 /EHsc /Zc:__cplusplus)
endif()

set_property(GLOBAL PROPERTY USE_FOLDERS ON)

add_subdirectory(src/core)
add_subdirectory(src/sysinfo)
add_subdirectory(src/specs)
add_subdirectory(src/framework)
add_subdirectory(src/report)
add_subdirectory(src/memory)
add_subdirectory(src/gpu)
add_subdirectory(src/storage)
add_subdirectory(app)
