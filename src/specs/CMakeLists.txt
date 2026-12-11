add_library(hwb_specs STATIC
  src/spec_db.cpp
  src/theoretical.cpp
)
target_include_directories(hwb_specs PUBLIC include)
target_link_libraries(hwb_specs PUBLIC hwb_core hwb_sysinfo)
set_target_properties(hwb_specs PROPERTIES FOLDER "modules")
