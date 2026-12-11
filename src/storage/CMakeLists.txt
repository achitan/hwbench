add_library(hwb_storage STATIC
  src/direct_io.cpp
  src/storage_module.cpp
)
target_include_directories(hwb_storage PUBLIC include PRIVATE src)
target_link_libraries(hwb_storage PUBLIC hwb_framework PRIVATE hwb_gpu)
set_target_properties(hwb_storage PROPERTIES FOLDER "modules")
