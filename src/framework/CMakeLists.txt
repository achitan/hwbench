add_library(hwb_framework STATIC
  src/module.cpp
)
target_include_directories(hwb_framework PUBLIC include)
target_link_libraries(hwb_framework PUBLIC hwb_core hwb_sysinfo hwb_specs)
set_target_properties(hwb_framework PROPERTIES FOLDER "modules")
