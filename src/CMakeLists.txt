add_library(mp_assets STATIC
    blocks/image.cpp
    blocks/embedded_pack.cpp
    blocks/block_assets.cpp
    blocks/block_geometry.cpp
    blocks/block_shapes.cpp
    blocks/block_decor.cpp
    blocks/block_furniture.cpp
    blocks/entity_models.cpp
    blocks/signs.cpp
)
include("${PROJECT_SOURCE_DIR}/cmake/Vanilla.cmake")
target_include_directories(mp_assets PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_include_directories(mp_assets SYSTEM PUBLIC "${stb_dir}")
target_link_libraries(mp_assets PUBLIC nlohmann_json::nlohmann_json)

add_library(mp_world STATIC
    storage/nbt.cpp
    storage/snapshot.cpp
    storage/game_data.cpp
    storage/temporary.cpp
    storage/world.cpp
    storage/block_entities.cpp
    storage/world_types.cpp
    terrain/terrain.cpp
    terrain/special_blocks.cpp
    streaming/pipeline.cpp
)
target_include_directories(mp_world SYSTEM PUBLIC "${glm_dir}")
target_link_libraries(mp_world PUBLIC mp_assets PRIVATE miniz leveldb)

add_library(mp_gpu STATIC
    render/gpu.cpp
    render/face_codec.cpp
    render/page_cache.cpp
    render/visibility.cpp
    view/camera.cpp
)
target_link_libraries(mp_gpu PUBLIC mp_world mp_ui)
add_library(mp_app STATIC
    app/app.cpp
    app/history.cpp
    app/benchmark.cpp
    ui/icons.cpp
    ui/input.cpp
    app/loading.cpp
    app/options.cpp
    platform/platform.cpp
    platform/chrome.cpp
    ui/ui.cpp
)
target_include_directories(mp_app SYSTEM PRIVATE ${DEPS}/nanosvg)
target_link_libraries(mp_app PUBLIC mp_gpu)
if(WIN32)
    target_link_libraries(mp_app PRIVATE dwmapi)
endif()

add_executable(map-previewer WIN32 app/main.cpp)
target_link_libraries(map-previewer PRIVATE mp_app)
