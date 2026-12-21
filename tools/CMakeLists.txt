add_executable(mp-inspect inspect.cpp)
target_link_libraries(mp-inspect PRIVATE mp_world)

if(WIN32)
    add_executable(mp-icon pack_icon.cpp)
    target_include_directories(mp-icon SYSTEM PRIVATE "${DEPS}/nanosvg" "${stb_dir}")
endif()

if(BUILD_TESTING)
    add_executable(mp-palette-audit EXCLUDE_FROM_ALL palette_audit.cpp)
    target_link_libraries(mp-palette-audit PRIVATE mp_world)
endif()
