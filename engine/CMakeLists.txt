add_library(hyko_miniaudio STATIC src/third_party/miniaudio.c)
target_include_directories(hyko_miniaudio SYSTEM PRIVATE ${miniaudio_SOURCE_DIR})
if(WIN32)
    target_link_libraries(hyko_miniaudio PUBLIC ole32 uuid avrt)
endif()
hyko_set_sanitizers(hyko_miniaudio)

add_library(hyko STATIC
    src/assets/AssetDatabase.cpp
    src/assets/DataAsset.cpp
    src/assets/AssetPack.cpp
    src/assets/AssetRefs.cpp
    src/assets/ResourceManager.cpp
    src/assets/SpriteAsset.cpp
    src/assets/SpriteSheet.cpp
    src/assets/TilemapOps.cpp
    src/audio/AudioEngine.cpp
    src/audio/AudioVoices.cpp
    src/audio/Sound.cpp
    src/core/Aabb.cpp
    src/core/ActionMap.cpp
    src/core/Application.cpp
    src/core/AssetPath.cpp
    src/core/CVar.cpp
    src/core/EventBus.cpp
    src/core/Input.cpp
    src/core/Log.cpp
    src/core/Localization.cpp
    src/core/Profiler.cpp
    src/core/Progress.cpp
    src/core/UserData.cpp
    src/core/Window.cpp
    src/map/MapImport.cpp
    src/map/MapLdtk.cpp
    src/map/MapTiledJson.cpp
    src/map/MapTileset.cpp
    src/map/MapXml.cpp
    src/mesh/Mesh.cpp
    src/mesh/MeshGltf.cpp
    src/mesh/MeshPrimitives.cpp
    src/mesh/MeshSkeleton.cpp
    src/navigation/Navigation2D.cpp
    src/navigation/Navigation3D.cpp
    src/physics/JoltUtil.cpp
    src/physics/PhysicsWorld.cpp
    src/physics/PhysicsWorld3D.cpp
    src/physics/PhysicsWorld3DQueries.cpp
    src/physics/PhysicsWorldQueries.cpp
    src/render/Camera.cpp
    src/render/DebugDraw.cpp
    src/render/DebugRenderer.cpp
    src/render/Environment.cpp
    src/render/Font.cpp
    src/render/Framebuffer.cpp
    src/render/Frustum.cpp
    src/render/GpuProfiler.cpp
    src/render/Lighting2D.cpp
    src/render/PostProcessStack.cpp
    src/render/Renderer2D.cpp
    src/render/Renderer3D.cpp
    src/render/Shader.cpp
    src/render/Shading.cpp
    src/render/ShadowMap.cpp
    src/render/Texture.cpp
    src/scene/AnimatorPose.cpp
    src/scene/Prefab.cpp
    src/scene/PrefabInstance.cpp
    src/scene/SceneCamera.cpp
    src/scene/SceneComponents.cpp
    src/scene/SceneEquality.cpp
    src/scene/SceneHierarchy.cpp
    src/scene/SceneLayers.cpp
    src/scene/SceneParticles.cpp
    src/scene/ScenePlayback.cpp
    src/scene/SceneRender2D.cpp
    src/scene/SceneRender3D.cpp
    src/scene/SceneSerializer.cpp
    src/scene/SceneUi.cpp
    src/scene/SerializeAudio.cpp
    src/scene/SerializeNavigation.cpp
    src/scene/SerializePhysics2D.cpp
    src/scene/SerializePhysics3D.cpp
    src/scene/SerializeRender.cpp
    src/scene/SerializeSprite.cpp
    src/scene/SerializeUi.cpp
    src/scene/TilemapComponent.cpp
    src/script/ScriptAsyncLoad.cpp
    src/script/ScriptAudio.cpp
    src/script/ScriptInstances.cpp
    src/script/ScriptLibrary.cpp
    src/script/ScriptNavigation.cpp
    src/script/ScriptPhysics.cpp
    src/script/ScriptRuntime.cpp
    src/script/ScriptScene.cpp
    src/script/ScriptUi.cpp
    src/script/ScriptWindow.cpp
    src/third_party/cgltf.c
)

target_include_directories(hyko PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_include_directories(hyko PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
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
# Recast/Detour stay private like Jolt.
target_link_libraries(hyko PRIVATE Recast Detour DetourCrowd)
target_link_libraries(hyko PUBLIC $<LINK_ONLY:Recast> $<LINK_ONLY:Detour> $<LINK_ONLY:DetourCrowd>)
foreach(hyko_recast_target Recast Detour DetourCrowd DetourTileCache DebugUtils)
    if(TARGET ${hyko_recast_target})
        hyko_set_sanitizers(${hyko_recast_target})
    endif()
endforeach()
target_link_libraries(hyko PRIVATE glfw glad nlohmann_json::nlohmann_json zlibstatic)
target_link_libraries(hyko PUBLIC hyko_miniaudio)
if(WIN32)
    target_link_libraries(hyko PRIVATE Xinput)
endif()

if(MSVC)
    set_source_files_properties(src/third_party/cgltf.c PROPERTIES COMPILE_OPTIONS "/w")
else()
    set_source_files_properties(src/third_party/cgltf.c PROPERTIES COMPILE_OPTIONS "-w")
endif()

hyko_set_warnings(hyko)
hyko_set_sanitizers(hyko)
