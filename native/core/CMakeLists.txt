# core: the base every other part uses. No Qt, SDL or Vulkan here.
add_library(lcd_core STATIC
    strict_fp.cpp
    strict_fp.hpp)
target_include_directories(lcd_core PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(lcd_core PUBLIC lcd_options)
