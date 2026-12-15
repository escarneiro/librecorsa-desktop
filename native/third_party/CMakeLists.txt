# V8's maths functions (see README.md). Its own warnings are not ours to fix, so it doesn't
# link lcd_options, but it has to round as the web version does: no fused multiply-add.
add_library(v8_math STATIC v8-math/src/base/ieee754.cc)
target_compile_features(v8_math PUBLIC cxx_std_20)
target_include_directories(v8_math SYSTEM PUBLIC v8-math v8-math/stand-ins)
if(MSVC)
    target_compile_options(v8_math PRIVATE /W0 /fp:precise)
else()
    target_compile_options(v8_math PRIVATE -w -ffp-contract=off)
endif()
