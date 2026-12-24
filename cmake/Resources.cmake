set(decoder "${PROJECT_SOURCE_DIR}/resources/shaders/face_decode.glsl")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${decoder}")
file(READ "${decoder}" face_decoder)
foreach(shader IN ITEMS terrain.vert terrain.frag lod.vert lod.frag glass.vert glass.frag visibility.comp prefix.comp compact.comp)
    set(path "${PROJECT_SOURCE_DIR}/resources/shaders/${shader}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${path}")
    string(REPLACE "." "_" variable "${shader}")
    file(READ "${path}" ${variable})
    string(REPLACE "// @face_decoder" "${face_decoder}" ${variable} "${${variable}}")
endforeach()
configure_file(cmake/shaders.hpp.in generated/shaders.hpp @ONLY)
target_include_directories(mp_gpu PRIVATE "${PROJECT_BINARY_DIR}/generated")

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/resources/assets/viewer.rcss"
    "${PROJECT_SOURCE_DIR}/resources/assets/map-previewer.svg"
    "${DEPS}/octicons/mark-github-16.svg"
)
file(READ "${PROJECT_SOURCE_DIR}/resources/assets/viewer.rcss" viewer_css)
file(READ "${PROJECT_SOURCE_DIR}/resources/assets/map-previewer.svg" viewer_svg)
file(READ "${DEPS}/octicons/mark-github-16.svg" github_svg)
configure_file(cmake/resources.hpp.in generated/resources.hpp @ONLY)
target_include_directories(mp_app PRIVATE "${PROJECT_BINARY_DIR}/generated")
if(WIN32)
    string(REPLACE "</svg>" "" map_art "${viewer_svg}")
    configure_file(resources/assets/mp-inspect.svg.in generated/mp-inspect.svg @ONLY)

    function(embed_application_icon target svg)
        set(description "Map Previewer")
        if(target STREQUAL "mp-inspect")
            set(description "Map Previewer - Bedrock Inspector")
        endif()
        set(icon "${PROJECT_BINARY_DIR}/generated/${target}.ico")
        set(resource "${PROJECT_BINARY_DIR}/generated/${target}.rc")
        add_custom_command(OUTPUT "${icon}"
            COMMAND mp-icon "${svg}" "${icon}"
            DEPENDS mp-icon "${svg}" VERBATIM
        )
        configure_file(cmake/application.rc.in "${resource}" @ONLY)
        add_custom_target(${target}-icon DEPENDS "${icon}")
        add_dependencies(${target} ${target}-icon)
        set_source_files_properties("${resource}" TARGET_DIRECTORY ${target} PROPERTIES OBJECT_DEPENDS "${icon}")
        if(MSVC)
            target_sources(${target} PRIVATE "${PROJECT_SOURCE_DIR}/packaging/windows/utf8.manifest")
        endif()
        target_sources(${target} PRIVATE "${resource}")
    endfunction()

    embed_application_icon(map-previewer "${PROJECT_SOURCE_DIR}/resources/assets/map-previewer.svg")
    embed_application_icon(mp-inspect "${PROJECT_BINARY_DIR}/generated/mp-inspect.svg")
endif()
