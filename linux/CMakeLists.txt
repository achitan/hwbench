# hwbench for Linux - aimed at older PCs (Ubuntu 22.04, GCC 11, NVIDIA 390 legacy driver).
# Needs only build-essential and cmake: every GPU / driver library is loaded at runtime.

cmake_minimum_required(VERSION 3.10)
project(hwbench_linux VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

find_package(Threads REQUIRED)

# No -march=native: one binary must run on any x86-64 CPU. AVX kernels are
# compiled with target attributes and chosen at runtime.
add_compile_options(-Wall -Wextra -Wshadow)

# Static libraries, one per module.
add_library(hwbl_common STATIC
    src/common/basics.cpp
    src/common/json.cpp
    src/common/result.cpp
    src/common/strings.cpp)
target_include_directories(hwbl_common PUBLIC src)
target_link_libraries(hwbl_common PUBLIC Threads::Threads)

add_library(hwbl_sysinfo STATIC
    src/sysinfo/cpu_info.cpp
    src/sysinfo/memory_info.cpp
    src/sysinfo/pci_info.cpp
    src/sysinfo/storage_info.cpp
    src/sysinfo/system_info.cpp
    src/sysinfo/system_load.cpp)
target_link_libraries(hwbl_sysinfo PUBLIC hwbl_common ${CMAKE_DL_LIBS})

add_library(hwbl_specs STATIC
    src/specs/spec_db.cpp
    src/specs/theoretical.cpp)
target_link_libraries(hwbl_specs PUBLIC hwbl_sysinfo)

add_library(hwbl_gpu STATIC
    src/gpu/cuda_backend.cpp
    src/gpu/opengl_backend.cpp)
target_link_libraries(hwbl_gpu PUBLIC hwbl_common ${CMAKE_DL_LIBS})

add_library(hwbl_bench STATIC
    src/bench/kernels.cpp
    src/bench/memory_module.cpp
    src/bench/cache_module.cpp
    src/bench/latency_module.cpp
    src/bench/gpu_module.cpp
    src/bench/direct_io.cpp
    src/bench/storage_module.cpp)
target_link_libraries(hwbl_bench PUBLIC hwbl_specs hwbl_gpu)

add_library(hwbl_report STATIC src/report/report.cpp)
target_link_libraries(hwbl_report PUBLIC hwbl_specs)

add_executable(hwbench src/app/main.cpp src/app/options.cpp)
target_link_libraries(hwbench PRIVATE hwbl_bench hwbl_report)
target_compile_definitions(hwbench PRIVATE HWBL_VERSION="${PROJECT_VERSION}")
set_target_properties(hwbench PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

# specs.json lives next to the executable; re-copied whenever it changes.
add_custom_command(
    OUTPUT ${CMAKE_BINARY_DIR}/specs.json
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/config/specs.json ${CMAKE_BINARY_DIR}/specs.json
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/config/specs.json)
add_custom_target(hwbench_specs ALL DEPENDS ${CMAKE_BINARY_DIR}/specs.json)
add_dependencies(hwbench hwbench_specs)
