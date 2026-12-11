add_library(hwb_report STATIC
  src/console_report.cpp
)
target_include_directories(hwb_report PUBLIC include)
target_link_libraries(hwb_report PUBLIC hwb_core hwb_sysinfo hwb_specs)
set_target_properties(hwb_report PROPERTIES FOLDER "modules")
