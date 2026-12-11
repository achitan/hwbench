add_library(hwb_core STATIC
  src/json.cpp
  src/log.cpp
  src/stats.cpp
  src/strings.cpp
)
target_include_directories(hwb_core PUBLIC include)
set_target_properties(hwb_core PROPERTIES FOLDER "modules")
