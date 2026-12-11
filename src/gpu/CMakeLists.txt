# ---- Backend interface -------------------------------------------------------
add_library(hwb_gpu_api STATIC api/src/gpu_device.cpp)
target_include_directories(hwb_gpu_api PUBLIC api/include)
target_link_libraries(hwb_gpu_api PUBLIC hwb_core)
set_target_properties(hwb_gpu_api PROPERTIES FOLDER "modules/gpu")

# ---- Backends (each optional) -------------------------------------------------
set(HWB_GPU_BACKEND_TARGETS "")
set(HWB_GPU_BACKEND_DEFINES "")

if(HWBENCH_ENABLE_D3D12)
  add_subdirectory(d3d12)
  list(APPEND HWB_GPU_BACKEND_TARGETS hwb_gpu_d3d12)
  list(APPEND HWB_GPU_BACKEND_DEFINES HWB_HAS_D3D12=1)
endif()

if(HWBENCH_ENABLE_CUDA)
  find_package(CUDAToolkit QUIET)
  if(CUDAToolkit_FOUND)
    message(STATUS "hwbench: CUDA backend enabled (CUDA ${CUDAToolkit_VERSION})")
    add_subdirectory(cuda)
    list(APPEND HWB_GPU_BACKEND_TARGETS hwb_gpu_cuda)
    list(APPEND HWB_GPU_BACKEND_DEFINES HWB_HAS_CUDA=1)
  else()
    message(STATUS "hwbench: CUDA Toolkit not found - CUDA backend disabled")
  endif()
endif()

if(HWBENCH_ENABLE_VULKAN)
  find_package(Vulkan QUIET)
  if(Vulkan_FOUND)
    message(STATUS "hwbench: Vulkan backend enabled (headers: ${Vulkan_INCLUDE_DIRS})")
    add_subdirectory(vulkan)
    list(APPEND HWB_GPU_BACKEND_TARGETS hwb_gpu_vulkan)
    list(APPEND HWB_GPU_BACKEND_DEFINES HWB_HAS_VULKAN=1)
  else()
    message(STATUS "hwbench: Vulkan SDK not found - Vulkan backend disabled (install the LunarG Vulkan SDK to enable)")
  endif()
endif()

# ---- Registry + GPU benchmark module ------------------------------------------
add_library(hwb_gpu STATIC
  src/backend_registry.cpp
  src/gpu_module.cpp
  src/gpu_theoretical.cpp
)
target_include_directories(hwb_gpu PUBLIC include)
target_link_libraries(hwb_gpu PUBLIC hwb_framework hwb_gpu_api PRIVATE ${HWB_GPU_BACKEND_TARGETS})
target_compile_definitions(hwb_gpu PRIVATE ${HWB_GPU_BACKEND_DEFINES})
set_target_properties(hwb_gpu PROPERTIES FOLDER "modules/gpu")
