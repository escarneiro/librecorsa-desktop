cmake_minimum_required(VERSION 3.25)
project(librecorsa_desktop VERSION 0.1.0 LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(LCD_BUILD_APP "Build the program, which needs Qt, SDL and Vulkan" ON)

include(cmake/CompileOptions.cmake)
include(CTest)

add_subdirectory(third_party)
add_subdirectory(core)
add_subdirectory(sim)
add_subdirectory(content)
if(LCD_BUILD_APP)
    # Here, for audio/, input/ and their tests
    find_package(SDL3 REQUIRED CONFIG COMPONENTS SDL3)
    add_subdirectory(audio)
    add_subdirectory(input)
    add_subdirectory(render)
    add_subdirectory(app)
endif()
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
