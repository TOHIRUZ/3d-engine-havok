# Compiles GLSL to SPIR-V at build time and embeds it, so the executable needs no shader files.
# shaders/mesh.vert becomes the array mesh_vert in "shaders/mesh_vert.h".
function(engine_add_shaders target)
    set(output_dir "${CMAKE_BINARY_DIR}/generated/shaders")
    file(MAKE_DIRECTORY "${output_dir}")
    file(GLOB includes CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/shaders/*.glsl")
    foreach(source IN LISTS ARGN)
        get_filename_component(name "${source}" NAME)
        string(REPLACE "." "_" symbol "${name}")
        set(output "${output_dir}/${symbol}.h")
        add_custom_command(
            OUTPUT "${output}"
            COMMAND glslang-standalone --quiet -V --target-env vulkan1.3 --vn ${symbol}
                    -o "${output}" "${CMAKE_SOURCE_DIR}/${source}"
            DEPENDS "${CMAKE_SOURCE_DIR}/${source}" ${includes} glslang-standalone
            COMMENT "Compiling shader ${name}"
            VERBATIM)
        list(APPEND outputs "${output}")
    endforeach()
    target_sources(${target} PRIVATE ${outputs})
    target_include_directories(${target} PRIVATE "${CMAKE_BINARY_DIR}/generated")
endfunction()
