# Only the Vulkan headers are needed at build time: vulkan-1.dll (shipped with every
# GPU driver) is loaded at runtime, so the exe still starts on machines without Vulkan.
add_library(hwb_gpu_vulkan STATIC src/vulkan_backend.cpp)
target_include_directories(hwb_gpu_vulkan PUBLIC include)
target_link_libraries(hwb_gpu_vulkan PUBLIC hwb_gpu_api PRIVATE Vulkan::Headers)
target_compile_definitions(hwb_gpu_vulkan PRIVATE VK_NO_PROTOTYPES)
set_target_properties(hwb_gpu_vulkan PROPERTIES FOLDER "modules/gpu")
