# The versioned ZIP is the only source of base textures, including on CI.
set(pack_archive "${PROJECT_SOURCE_DIR}/resources/resource_pack.zip")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${pack_archive}")
if(NOT EXISTS "${pack_archive}")
    message(FATAL_ERROR "Missing resources/resource_pack.zip. Check out the full source tree.")
endif()
file(SHA256 "${pack_archive}" MP_PACK_SHA256)
if(NOT MP_PACK_SHA256 STREQUAL "f9667ff024c9275389aca7dc7db1ec8c184fd6fac5c038856abd1c3a8329d9f9")
    message(FATAL_ERROR "Unexpected SHA-256 for resources/resource_pack.zip: ${MP_PACK_SHA256}")
endif()

# Compile the pack once into mp_assets. Consumers share the target, not a runtime DLL.
find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
set(pack_index "${PROJECT_BINARY_DIR}/generated/vanilla.inc")
set(pack_generator "${PROJECT_SOURCE_DIR}/scripts/embed_pack.py")
add_custom_command(OUTPUT "${pack_index}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${PROJECT_BINARY_DIR}/generated"
    COMMAND "${Python3_EXECUTABLE}" -B "${pack_generator}" "${pack_archive}" "${pack_index}"
    DEPENDS "${pack_archive}" "${pack_generator}"
    COMMENT "Generating embedded vanilla textures and file index"
    VERBATIM
)
target_sources(mp_assets PRIVATE "${pack_index}")
target_include_directories(mp_assets PRIVATE "${PROJECT_BINARY_DIR}/generated")
