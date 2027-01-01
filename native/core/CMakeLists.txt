# core: the base every other part uses. No Qt, SDL or Vulkan here.
add_library(lcd_core STATIC
    clip_plan.cpp
    clip_plan.hpp
    curve.cpp
    curve.hpp
    exact_math.cpp
    exact_math.hpp
    jsmath.cpp
    jsmath.hpp
    js_text.cpp
    js_text.hpp
    latest.hpp
    matrix.cpp
    matrix.hpp
    quaternion.hpp
    seeded_chance.hpp
    strict_fp.cpp
    strict_fp.hpp
    system_load.cpp
    system_load.hpp
    vector3.hpp)
target_include_directories(lcd_core PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(lcd_core PUBLIC lcd_options)
target_link_libraries(lcd_core PRIVATE v8_math core_math)
if(WIN32)
    # The processors' times (system_load.cpp)
    target_link_libraries(lcd_core PRIVATE ntdll)
endif()
