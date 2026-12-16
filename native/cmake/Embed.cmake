# lcd_embed(<target> <file> <symbol>): makes a file part of the target, with nothing to ship beside the program.
# "embedded/<symbol>.hpp" then has `inline constexpr unsigned char <symbol>[]`.
function(lcd_embed target file symbol)
    set(source ${CMAKE_CURRENT_SOURCE_DIR}/${file})
    set(out_dir ${CMAKE_CURRENT_BINARY_DIR}/generated)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${source})
    # As numbers, since compilers limit how long a text may be
    file(READ ${source} bytes HEX)
    string(REGEX REPLACE "(................................)" "\\1\n" bytes "${bytes}")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${bytes}")
    file(CONFIGURE OUTPUT ${out_dir}/embedded/${symbol}.hpp
        CONTENT "#pragma once\n\ninline constexpr unsigned char ${symbol}[] = {\n@bytes@\n};\n" @ONLY)
    target_include_directories(${target} PRIVATE ${out_dir})
endfunction()
