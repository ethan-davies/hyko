enable_testing()

add_executable(lifetime src/Lifetime.cpp)
target_link_libraries(lifetime PRIVATE hyko)
target_compile_features(lifetime PRIVATE cxx_std_20)

hyko_set_warnings(lifetime)
hyko_set_sanitizers(lifetime)
hyko_copy_runtime_dlls(lifetime)

add_executable(camera src/Camera.cpp)
target_link_libraries(camera PRIVATE hyko)
target_compile_features(camera PRIVATE cxx_std_20)

hyko_set_warnings(camera)
hyko_set_sanitizers(camera)
hyko_copy_runtime_dlls(camera)

add_executable(sorting src/Sorting.cpp)
target_link_libraries(sorting PRIVATE hyko)
target_compile_features(sorting PRIVATE cxx_std_20)

hyko_set_warnings(sorting)
hyko_set_sanitizers(sorting)
hyko_copy_runtime_dlls(sorting)

add_executable(events src/Events.cpp)
target_link_libraries(events PRIVATE hyko)
target_compile_features(events PRIVATE cxx_std_20)

hyko_set_warnings(events)
hyko_set_sanitizers(events)
hyko_copy_runtime_dlls(events)

add_library(sample_behaviors SHARED behaviors/Sample.cpp)
target_include_directories(sample_behaviors PRIVATE ${CMAKE_SOURCE_DIR}/engine/include)
target_compile_features(sample_behaviors PRIVATE cxx_std_20)
set_target_properties(sample_behaviors PROPERTIES PREFIX "" OUTPUT_NAME "sample_behaviors")
hyko_set_warnings(sample_behaviors)
hyko_set_sanitizers(sample_behaviors)

add_executable(prefabs src/Prefabs.cpp)
target_link_libraries(prefabs PRIVATE hyko)
target_compile_features(prefabs PRIVATE cxx_std_20)
hyko_set_warnings(prefabs)
hyko_set_sanitizers(prefabs)
hyko_copy_runtime_dlls(prefabs)

add_executable(scripts src/Scripts.cpp)
target_link_libraries(scripts PRIVATE hyko)
target_compile_features(scripts PRIVATE cxx_std_20)
add_dependencies(scripts sample_behaviors)
add_custom_command(
    TARGET scripts POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:sample_behaviors> $<TARGET_FILE_DIR:scripts>
    VERBATIM
)
hyko_set_warnings(scripts)
hyko_set_sanitizers(scripts)
hyko_copy_runtime_dlls(scripts)

add_executable(animator src/Animator.cpp)
target_link_libraries(animator PRIVATE hyko)
target_compile_features(animator PRIVATE cxx_std_20)
hyko_set_warnings(animator)
hyko_set_sanitizers(animator)
hyko_copy_runtime_dlls(animator)

add_executable(animation_advanced src/AnimationAdvanced.cpp)
target_link_libraries(animation_advanced PRIVATE hyko)
target_compile_features(animation_advanced PRIVATE cxx_std_20)
hyko_set_warnings(animation_advanced)
hyko_set_sanitizers(animation_advanced)
hyko_copy_runtime_dlls(animation_advanced)

add_executable(physics src/Physics.cpp)
target_link_libraries(physics PRIVATE hyko)
target_compile_features(physics PRIVATE cxx_std_20)
hyko_set_warnings(physics)
hyko_set_sanitizers(physics)
hyko_copy_runtime_dlls(physics)

add_executable(physics3d src/Physics3D.cpp)
target_link_libraries(physics3d PRIVATE hyko)
target_compile_features(physics3d PRIVATE cxx_std_20)
hyko_set_warnings(physics3d)
hyko_set_sanitizers(physics3d)
hyko_copy_runtime_dlls(physics3d)

add_executable(stage_g src/StageG.cpp)
target_link_libraries(stage_g PRIVATE hyko)
target_compile_features(stage_g PRIVATE cxx_std_20)

hyko_set_warnings(stage_g)
hyko_set_sanitizers(stage_g)
hyko_copy_runtime_dlls(stage_g)

add_executable(ui src/Ui.cpp)
target_link_libraries(ui PRIVATE hyko)
target_compile_features(ui PRIVATE cxx_std_20)
hyko_set_warnings(ui)
hyko_set_sanitizers(ui)
hyko_copy_runtime_dlls(ui)

add_executable(text src/Text.cpp)
target_link_libraries(text PRIVATE hyko)
target_compile_features(text PRIVATE cxx_std_20)

hyko_set_warnings(text)
hyko_set_sanitizers(text)
hyko_copy_runtime_dlls(text)

add_executable(audio src/Audio.cpp)
target_link_libraries(audio PRIVATE hyko)
target_compile_features(audio PRIVATE cxx_std_20)
hyko_set_warnings(audio)
hyko_set_sanitizers(audio)
hyko_copy_runtime_dlls(audio)

add_executable(scene_lifecycle src/SceneLifecycle.cpp)
target_link_libraries(scene_lifecycle PRIVATE hyko)
target_compile_features(scene_lifecycle PRIVATE cxx_std_20)

hyko_set_warnings(scene_lifecycle)
hyko_set_sanitizers(scene_lifecycle)
hyko_copy_runtime_dlls(scene_lifecycle)

add_executable(mesh src/Mesh.cpp)
target_link_libraries(mesh PRIVATE hyko)
target_compile_features(mesh PRIVATE cxx_std_20)
hyko_set_warnings(mesh)
hyko_set_sanitizers(mesh)
hyko_copy_runtime_dlls(mesh)

add_executable(lighting3d src/Lighting3D.cpp)
target_link_libraries(lighting3d PRIVATE hyko)
target_compile_features(lighting3d PRIVATE cxx_std_20)
hyko_set_warnings(lighting3d)
hyko_set_sanitizers(lighting3d)
hyko_copy_runtime_dlls(lighting3d)

add_executable(shading src/Shading.cpp)
target_link_libraries(shading PRIVATE hyko)
target_compile_features(shading PRIVATE cxx_std_20)
hyko_set_warnings(shading)
hyko_set_sanitizers(shading)
hyko_copy_runtime_dlls(shading)

add_executable(post_process src/PostProcess.cpp)
target_link_libraries(post_process PRIVATE hyko)
target_compile_features(post_process PRIVATE cxx_std_20)
hyko_set_warnings(post_process)
hyko_set_sanitizers(post_process)
hyko_copy_runtime_dlls(post_process)

add_executable(tilemap src/Tilemap.cpp)
target_link_libraries(tilemap PRIVATE hyko)
target_compile_features(tilemap PRIVATE cxx_std_20)
hyko_set_warnings(tilemap)
hyko_set_sanitizers(tilemap)
hyko_copy_runtime_dlls(tilemap)

add_executable(transform src/Transform.cpp)
target_link_libraries(transform PRIVATE hyko)
target_compile_features(transform PRIVATE cxx_std_20)
hyko_set_warnings(transform)
hyko_set_sanitizers(transform)
hyko_copy_runtime_dlls(transform)

add_executable(packaging src/Packaging.cpp)
target_link_libraries(packaging PRIVATE hyko)
target_compile_features(packaging PRIVATE cxx_std_20)
hyko_set_warnings(packaging)
hyko_set_sanitizers(packaging)
hyko_copy_runtime_dlls(packaging)

add_executable(platform src/Platform.cpp)
target_link_libraries(platform PRIVATE hyko)
target_compile_features(platform PRIVATE cxx_std_20)
hyko_set_warnings(platform)
hyko_set_sanitizers(platform)
hyko_copy_runtime_dlls(platform)

add_executable(debug_draw src/DebugDraw.cpp)
target_link_libraries(debug_draw PRIVATE hyko)
target_compile_features(debug_draw PRIVATE cxx_std_20)
hyko_set_warnings(debug_draw)
hyko_set_sanitizers(debug_draw)
hyko_copy_runtime_dlls(debug_draw)

add_executable(scene_serializer src/SceneSerializer.cpp)
target_link_libraries(scene_serializer PRIVATE hyko nlohmann_json::nlohmann_json)
target_compile_features(scene_serializer PRIVATE cxx_std_20)
hyko_set_warnings(scene_serializer)
hyko_set_sanitizers(scene_serializer)
hyko_copy_runtime_dlls(scene_serializer)

add_executable(exporter
    src/Exporter.cpp
    ${CMAKE_SOURCE_DIR}/editor/src/session/Exporter.cpp
    ${CMAKE_SOURCE_DIR}/editor/src/session/Project.cpp
)
target_include_directories(exporter PRIVATE ${CMAKE_SOURCE_DIR}/editor/src)
target_link_libraries(exporter PRIVATE hyko nlohmann_json::nlohmann_json)
if(WIN32)
    target_link_libraries(exporter PRIVATE shell32)
endif()
target_compile_features(exporter PRIVATE cxx_std_20)
file(TO_CMAKE_PATH "${CMAKE_CXX_COMPILER}" HYKO_TEST_CXX_COMPILER_PATH)
file(TO_CMAKE_PATH "${CMAKE_C_COMPILER}" HYKO_TEST_C_COMPILER_PATH)
file(TO_CMAKE_PATH "${CMAKE_SOURCE_DIR}/engine/include" HYKO_TEST_ENGINE_INCLUDE)
file(TO_CMAKE_PATH "${CMAKE_SOURCE_DIR}/editor/templates/scripts" HYKO_TEST_SCRIPT_TEMPLATE)
get_property(HYKO_TEST_IS_MULTI_CONFIG GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(HYKO_TEST_IS_MULTI_CONFIG)
    set(HYKO_TEST_MULTI_CONFIG_VALUE 1)
else()
    set(HYKO_TEST_MULTI_CONFIG_VALUE 0)
endif()
target_compile_definitions(exporter PRIVATE
    HYKO_MULTI_CONFIG=${HYKO_TEST_MULTI_CONFIG_VALUE}
    "HYKO_GENERATOR=\"${CMAKE_GENERATOR}\""
    "HYKO_CXX_COMPILER=\"${HYKO_TEST_CXX_COMPILER_PATH}\""
    "HYKO_C_COMPILER=\"${HYKO_TEST_C_COMPILER_PATH}\""
    "HYKO_INCLUDE_DIR=\"${HYKO_TEST_ENGINE_INCLUDE}\""
    "HYKO_SCRIPT_TEMPLATE=\"${HYKO_TEST_SCRIPT_TEMPLATE}\""
    "HYKO_BUILD_CONFIG=\"$<CONFIG>\""
    "HYKO_RUNTIME_EXE=\"$<TARGET_FILE:hyko_runtime>\""
)
hyko_set_warnings(exporter)
hyko_set_sanitizers(exporter)
hyko_copy_runtime_dlls(exporter)
add_dependencies(exporter hyko_runtime)

# sample_behaviors is a script library loaded by the scripts test, not a test itself.
add_executable(asset_database src/AssetDatabase.cpp)
target_link_libraries(asset_database PRIVATE hyko)
target_compile_features(asset_database PRIVATE cxx_std_20)
hyko_set_warnings(asset_database)
hyko_set_sanitizers(asset_database)
hyko_copy_runtime_dlls(asset_database)

add_executable(scenes_and_data_assets src/ScenesAndDataAssets.cpp)
target_link_libraries(scenes_and_data_assets PRIVATE hyko)
target_compile_features(scenes_and_data_assets PRIVATE cxx_std_20)
hyko_set_warnings(scenes_and_data_assets)
hyko_set_sanitizers(scenes_and_data_assets)
hyko_copy_runtime_dlls(scenes_and_data_assets)

set(HYKO_ENGINE_TESTS
    lifetime
    camera
    sorting
    events
    prefabs
    scripts
    animator
    animation_advanced
    physics
    physics3d
    stage_g
    ui
    text
    audio
    scene_lifecycle
    transform
    mesh
    lighting3d
    shading
    tilemap
    post_process
    debug_draw
    packaging
    platform
    scene_serializer
    exporter
    asset_database
    scenes_and_data_assets
    profiler_and_cvar
    navigation2d
    navigation3d
)

add_executable(profiler_and_cvar src/ProfilerAndCVar.cpp)
target_link_libraries(profiler_and_cvar PRIVATE hyko)
target_compile_features(profiler_and_cvar PRIVATE cxx_std_20)
hyko_set_warnings(profiler_and_cvar)
hyko_set_sanitizers(profiler_and_cvar)
hyko_copy_runtime_dlls(profiler_and_cvar)

add_executable(navigation2d src/Navigation2D.cpp)
target_link_libraries(navigation2d PRIVATE hyko)
target_compile_features(navigation2d PRIVATE cxx_std_20)
hyko_set_warnings(navigation2d)
hyko_set_sanitizers(navigation2d)
hyko_copy_runtime_dlls(navigation2d)

add_executable(navigation3d src/Navigation3D.cpp)
target_link_libraries(navigation3d PRIVATE hyko)
target_compile_features(navigation3d PRIVATE cxx_std_20)
hyko_set_warnings(navigation3d)
hyko_set_sanitizers(navigation3d)
hyko_copy_runtime_dlls(navigation3d)

foreach(hyko_test IN LISTS HYKO_ENGINE_TESTS)
    add_test(NAME ${hyko_test} COMMAND ${hyko_test})
endforeach()
