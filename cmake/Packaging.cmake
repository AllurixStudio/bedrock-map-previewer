include_guard(GLOBAL)
if(NOT WIN32 OR NOT CMAKE_BUILD_TYPE STREQUAL "Release")
    return()
endif()

add_custom_target(portable
    COMMAND "${CMAKE_COMMAND}" --install "${PROJECT_BINARY_DIR}"
    DEPENDS map-previewer mp-inspect VERBATIM
)

# Use the same install rules on a separate, clean staging tree. A local run can
# leave private settings, recent worlds or map snapshots in the portable folder.
string(JSON nsis_directory GET "${dependency_lock}" nsis folder)
set(MP_MAKENSIS "${DEPS}/${nsis_directory}/makensis.exe" CACHE FILEPATH "NSIS Unicode compiler")
set(MP_PACKAGE_NAME "MapPreviewer-${PROJECT_VERSION}-windows-x64")
set(MP_PACKAGE_DIR "${PROJECT_SOURCE_DIR}/dist/packages")
# Use a separate stage from older distributions that installed loose textures.
set(MP_STAGE "stage-embedded-${PROJECT_VERSION}")
set(MP_STAGE_DIR "${PROJECT_BINARY_DIR}/packaging/${MP_STAGE}")
set(MP_SETUP "${MP_PACKAGE_NAME}-setup.exe")
set(MP_PORTABLE "${MP_PACKAGE_NAME}-portable.zip")
get_property(MP_LICENSES GLOBAL PROPERTY MP_LICENSES)
set(MP_PACKAGING "${PROJECT_SOURCE_DIR}/packaging/windows")
configure_file("${MP_PACKAGING}/installer.nsi.in" "packaging/installer.nsi" @ONLY)
configure_file("${MP_PACKAGING}/package.cmake.in" "packaging/package.cmake" @ONLY)
add_custom_target(windows-distribute
    COMMAND "${CMAKE_COMMAND}" -P "${PROJECT_BINARY_DIR}/packaging/package.cmake"
    DEPENDS portable
    COMMENT "Packaging Map Previewer ${PROJECT_VERSION} for Windows x64"
    VERBATIM
)
