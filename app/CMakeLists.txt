add_executable(hwbench
  main.cpp
  options.cpp
  options.h
  report_file.cpp
  report_file.h
)
target_link_libraries(hwbench PRIVATE
  hwb_core hwb_sysinfo hwb_specs hwb_framework hwb_report
  hwb_memory hwb_gpu hwb_storage
)

# Ship the spec database next to the executable. A real dependency (not POST_BUILD),
# so editing config/specs.json is picked up even when the exe does not need relinking.
add_custom_command(
  OUTPUT  ${CMAKE_CURRENT_BINARY_DIR}/specs.json
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          ${PROJECT_SOURCE_DIR}/config/specs.json ${CMAKE_CURRENT_BINARY_DIR}/specs.json
  DEPENDS ${PROJECT_SOURCE_DIR}/config/specs.json
  COMMENT "Copying specs.json")
add_custom_target(hwbench_specs ALL DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/specs.json)
add_dependencies(hwbench hwbench_specs)

set_target_properties(hwbench PROPERTIES
  VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:hwbench>")
