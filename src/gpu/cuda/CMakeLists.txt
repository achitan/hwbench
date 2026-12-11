# CUDA via the *driver* API (nvcuda.dll), loaded at runtime. No CUDA Toolkit is needed
# to build or run: the NVIDIA graphics driver provides nvcuda.dll on every machine with
# an NVIDIA GPU, and CUDA then works on every GPU that driver supports.
add_library(hwb_gpu_cuda STATIC
  src/cuda_backend.cpp
  src/cuda_driver_api.h
)
target_include_directories(hwb_gpu_cuda PUBLIC include)
target_link_libraries(hwb_gpu_cuda PUBLIC hwb_gpu_api)
set_target_properties(hwb_gpu_cuda PROPERTIES FOLDER "modules/gpu")
