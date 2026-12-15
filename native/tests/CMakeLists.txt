add_executable(lcd_tests
    jsmath_test.cpp
    main.cpp
    strict_fp_test.cpp)
# SYSTEM: our warnings are not for other people's code
target_include_directories(lcd_tests SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
target_link_libraries(lcd_tests PRIVATE lcd_core)

add_test(NAME unit COMMAND lcd_tests)
