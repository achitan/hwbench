add_library(hwb_memory STATIC
  src/memory_kernels.cpp
  src/memory_module.cpp
)
target_include_directories(hwb_memory PUBLIC include PRIVATE src)
target_link_libraries(hwb_memory PUBLIC hwb_framework)
set_target_properties(hwb_memory PROPERTIES FOLDER "modules")
