add_library(hwb_gpu_d3d12 STATIC src/d3d12_backend.cpp)
target_include_directories(hwb_gpu_d3d12 PUBLIC include)
target_link_libraries(hwb_gpu_d3d12 PUBLIC hwb_gpu_api PRIVATE d3d12 dxgi)
set_target_properties(hwb_gpu_d3d12 PROPERTIES FOLDER "modules/gpu")
