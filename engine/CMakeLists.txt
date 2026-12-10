add_library(hyko_miniaudio STATIC src/miniaudio.c)
target_include_directories(hyko_miniaudio SYSTEM PRIVATE ${miniaudio_SOURCE_DIR})
if(WIN32)
    target_link_libraries(hyko_miniaudio PUBLIC ole32 uuid avrt)
endif()
hyko_set_sanitizers(hyko_miniaudio)

add_library(hyko STATIC
    src/Aabb.cpp
    src/ActionMap.cpp
    src/Application.cpp
    src/AssetPath.cpp
    src/EventBus.cpp
    src/Environment.cpp
    src/Audio.cpp
    src/Font.cpp
    src/Framebuffer.cpp
    src/Frustum.cpp
    src/Input.cpp
    src/Lighting2D.cpp
    src/Log.cpp
    src/Camera.cpp
    src/cgltf.c
    src/DebugDraw.cpp
    src/DebugRenderer.cpp
    src/Mesh.cpp
    src/PhysicsWorld.cpp
    src/PhysicsWorld3D.cpp
    src/PostProcessStack.cpp
    src/Progress.cpp
    src/Renderer2D.cpp
    src/Renderer3D.cpp
    src/ResourceManager.cpp
    src/Prefab.cpp
    src/Scene.cpp
    src/SceneSerializer.cpp
    src/ScriptRuntime.cpp
    src/Shader.cpp
    src/Shading.cpp
    src/ShadowMap.cpp
    src/SpriteAsset.cpp
    src/SpriteSheet.cpp
    src/Texture.cpp
    src/TilemapOps.cpp
    src/MapImport.cpp
    src/Window.cpp
)

target_include_directories(hyko PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
# stb_image.h is included with STB_IMAGE_IMPLEMENTATION, so treat it as a
# system header and keep its warnings out of this target.
target_include_directories(hyko SYSTEM PRIVATE ${CMAKE_SOURCE_DIR}/third_party/stb)
target_include_directories(hyko SYSTEM PRIVATE ${miniaudio_SOURCE_DIR})
target_include_directories(hyko SYSTEM PRIVATE ${cgltf_SOURCE_DIR})
target_compile_features(hyko PUBLIC cxx_std_20)
target_compile_definitions(hyko PRIVATE $<$<CONFIG:Debug>:HYKO_DEBUG>)

file(TO_CMAKE_PATH "${CMAKE_SOURCE_DIR}/assets" HYKO_ASSET_DIR)
target_compile_definitions(hyko PUBLIC "HYKO_ASSET_DIR=\"${HYKO_ASSET_DIR}\"")

target_link_libraries(hyko PUBLIC glm::glm box2d::box2d)
# Jolt headers stay private. LINK_ONLY still propagates the static library to dependents.
target_link_libraries(hyko PRIVATE Jolt)
target_link_libraries(hyko PUBLIC $<LINK_ONLY:Jolt>)
if(TARGET Jolt)
    hyko_set_sanitizers(Jolt)
endif()
target_link_libraries(hyko PRIVATE glfw glad nlohmann_json::nlohmann_json zlibstatic)
target_link_libraries(hyko PUBLIC hyko_miniaudio)

if(MSVC)
    set_source_files_properties(src/cgltf.c PROPERTIES COMPILE_OPTIONS "/w")
else()
    set_source_files_properties(src/cgltf.c PROPERTIES COMPILE_OPTIONS "-w")
endif()

hyko_set_warnings(hyko)
hyko_set_sanitizers(hyko)
