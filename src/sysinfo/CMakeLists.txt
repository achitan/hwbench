add_library(hwb_sysinfo STATIC
  src/cpu_info.cpp
  src/devnode_util.cpp
  src/memory_info.cpp
  src/pci_info.cpp
  src/storage_info.cpp
  src/system_info.cpp
  src/system_load.cpp
)
target_include_directories(hwb_sysinfo PUBLIC include PRIVATE src)
target_link_libraries(hwb_sysinfo PUBLIC hwb_core PRIVATE setupapi cfgmgr32 pdh)
set_target_properties(hwb_sysinfo PROPERTIES FOLDER "modules")
