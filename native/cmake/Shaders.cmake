# lcd_add_shaders(<target> <file>...): compiles GLSL to SPIR-V and makes it part of the target, with no files to ship.
# shaders/name.vert becomes `const uint32_t name_vert[]` in the header "shaders/name.vert.h".
function(lcd_add_shaders target)
    set(out_dir ${CMAKE_CURRENT_BINARY_DIR}/generated)
    foreach(shader ${ARGN})
        get_filename_component(name ${shader} NAME)
        string(MAKE_C_IDENTIFIER ${name} symbol)
        set(header ${out_dir}/shaders/${name}.h)
        add_custom_command(
            OUTPUT ${header}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${out_dir}/shaders
            COMMAND Vulkan::glslangValidator --quiet --target-env vulkan1.3 --vn ${symbol} --depfile ${header}.d
                    -o ${header} ${CMAKE_CURRENT_SOURCE_DIR}/${shader}
            DEPENDS ${shader}
            DEPFILE ${header}.d
            COMMENT "Compiling shader ${name}"
            VERBATIM)
        target_sources(${target} PRIVATE ${shader} ${header})
    endforeach()
    target_include_directories(${target} PRIVATE ${out_dir})
endfunction()
