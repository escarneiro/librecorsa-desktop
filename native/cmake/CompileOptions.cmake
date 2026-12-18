# lcd_options: compile settings every target of ours links to (never third-party code).

option(LCD_WERROR "Treat warnings as errors" OFF)
set(LCD_SANITIZE "" CACHE STRING "Sanitizers to build with, as -fsanitize= takes them (GCC and Clang)")

add_library(lcd_options INTERFACE)
target_compile_features(lcd_options INTERFACE cxx_std_20)

if(MSVC)
    target_compile_options(lcd_options INTERFACE /W4 /permissive- /utf-8 /fp:precise)
    target_compile_definitions(lcd_options INTERFACE NOMINMAX WIN32_LEAN_AND_MEAN)
    if(LCD_WERROR)
        target_compile_options(lcd_options INTERFACE /WX)
    endif()
else()
    target_compile_options(lcd_options INTERFACE
        -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wnon-virtual-dtor -Wold-style-cast -Woverloaded-virtual
        # The physics is compared bit for bit with the web version, where a*b+c always rounds twice. Compilers may
        # otherwise fuse it into one operation on CPUs that have it, and the results would depend on the CPU.
        -ffp-contract=off)
    if(LCD_WERROR)
        target_compile_options(lcd_options INTERFACE -Werror)
    endif()
endif()

if(LCD_SANITIZE)
    if(MSVC)
        message(FATAL_ERROR "LCD_SANITIZE is for GCC and Clang")
    endif()
    # Everything linked together has to be built with the same sanitizer, so this is global
    add_compile_options(-fsanitize=${LCD_SANITIZE} -fno-sanitize-recover=all -fno-omit-frame-pointer)
    add_link_options(-fsanitize=${LCD_SANITIZE})
endif()
