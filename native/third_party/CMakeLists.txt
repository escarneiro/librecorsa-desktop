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

# CORE-MATH's correctly rounded functions, which physics V4 uses (core/exact_math). Rounded correctly, each has one
# answer per input, the same as upstream's Rust gets from its own library. C, with GCC's and Clang's extensions
add_library(core_math STATIC
    core-math/binary64/acos/acos.c core-math/binary64/asin/asin.c core-math/binary64/atan/atan.c
    core-math/binary64/atan2/atan2.c core-math/binary64/cos/cos.c core-math/binary64/exp/exp.c
    core-math/binary64/hypot/hypot.c core-math/binary64/log/log.c core-math/binary64/log10/log10.c
    core-math/binary64/pow/pow.c core-math/binary64/sin/sin.c core-math/binary64/tan/tan.c)
target_compile_options(core_math PRIVATE -w -O2)
set_target_properties(core_math PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Basis Universal's transcoder, for KTX2 pictures: to the desktops' BC formats and plain RGBA only (what the web
# version gives a desktop), so the tables of the other formats aren't here
find_package(PkgConfig REQUIRED)
pkg_check_modules(LCD_ZSTD REQUIRED IMPORTED_TARGET libzstd)
add_library(basisu_transcoder STATIC basisu/transcoder/basisu_transcoder.cpp)
target_compile_features(basisu_transcoder PUBLIC cxx_std_17)
target_include_directories(basisu_transcoder SYSTEM PUBLIC basisu/transcoder)
# NDEBUG: its assertions would end the program at a damaged file, which it then refuses in the ordinary way
target_compile_definitions(basisu_transcoder PRIVATE NDEBUG
    BASISD_SUPPORT_KTX2=1 BASISD_SUPPORT_KTX2_ZSTD=1 BASISD_SUPPORT_UASTC_HDR=0 BASISD_SUPPORT_BC7_MODE5=0
    BASISD_SUPPORT_PVRTC1=0 BASISD_SUPPORT_PVRTC2=0 BASISD_SUPPORT_ETC2_EAC_A8=0 BASISD_SUPPORT_ETC2_EAC_RG11=0
    BASISD_SUPPORT_ASTC=0 BASISD_SUPPORT_ATC=0 BASISD_SUPPORT_FXT1=0)
target_link_libraries(basisu_transcoder PRIVATE PkgConfig::LCD_ZSTD)
if(MSVC)
    target_compile_options(basisu_transcoder PRIVATE /W0)
else()
    # As its own build does: it reads memory as other types
    target_compile_options(basisu_transcoder PRIVATE -w -fno-strict-aliasing)
    # And blocks wherever they lie in a file; its other undefined behaviour stays checked
    if(LCD_SANITIZE MATCHES "undefined")
        target_compile_options(basisu_transcoder PRIVATE -fno-sanitize=alignment)
    endif()
endif()
