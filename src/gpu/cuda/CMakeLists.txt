# Uses only the CUDA runtime API from plain C++: no nvcc / .cu files are needed,
# so the backend builds with any MSVC version the toolkit's headers accept.
add_library(hwb_gpu_cuda STATIC src/cuda_backend.cpp)
target_include_directories(hwb_gpu_cuda PUBLIC include)
target_link_libraries(hwb_gpu_cuda PUBLIC hwb_gpu_api PRIVATE CUDA::cudart_static)
set_target_properties(hwb_gpu_cuda PROPERTIES FOLDER "modules/gpu")
