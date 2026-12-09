add_executable(editor
    src/main.cpp
    src/AudioManager.cpp
    src/Editor.cpp
    src/EditorConfig.cpp
    src/EditorContent.cpp
    src/EditorGizmos.cpp
    src/EditorHierarchy.cpp
    src/EditorInspector.cpp
    src/EditorSession.cpp
    src/EditorViewport.cpp
    src/History.cpp
    src/InputEditor.cpp
    src/PerformanceMonitor.cpp
    src/SpriteEditor.cpp
    src/SpritePicker.cpp
    src/UiEditor.cpp
    src/NativeFileDialog.cpp
    src/Exporter.cpp
    src/Project.cpp
    src/ScriptBuild.cpp
)
target_sources(editor PRIVATE ${imguizmo_SOURCE_DIR}/src/ImGuizmo.cpp)
target_include_directories(editor PRIVATE ${imguizmo_SOURCE_DIR}/src)
target_link_libraries(editor PRIVATE hyko imgui glfw glad nlohmann_json::nlohmann_json)
if(WIN32)
    target_link_libraries(editor PRIVATE comdlg32 ole32 shell32 uuid)
endif()
target_compile_features(editor PRIVATE cxx_std_20)

file(TO_CMAKE_PATH "${CMAKE_CXX_COMPILER}" HYKO_CXX_COMPILER_PATH)
file(TO_CMAKE_PATH "${CMAKE_C_COMPILER}" HYKO_C_COMPILER_PATH)
file(TO_CMAKE_PATH "${CMAKE_SOURCE_DIR}/engine/include" HYKO_ENGINE_INCLUDE)
file(TO_CMAKE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/templates/scripts" HYKO_SCRIPT_TEMPLATE)
get_property(HYKO_IS_MULTI_CONFIG GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(HYKO_IS_MULTI_CONFIG)
    set(HYKO_MULTI_CONFIG_VALUE 1)
else()
    set(HYKO_MULTI_CONFIG_VALUE 0)
endif()
if(HYKO_ENABLE_SANITIZERS AND HYKO_SANITIZERS_WORK)
    set(HYKO_SANITIZE_VALUE 1)
else()
    set(HYKO_SANITIZE_VALUE 0)
endif()
target_compile_definitions(editor PRIVATE
    HYKO_MULTI_CONFIG=${HYKO_MULTI_CONFIG_VALUE}
    HYKO_SANITIZE=${HYKO_SANITIZE_VALUE}
    "HYKO_GENERATOR=\"${CMAKE_GENERATOR}\""
    "HYKO_CXX_COMPILER=\"${HYKO_CXX_COMPILER_PATH}\""
    "HYKO_C_COMPILER=\"${HYKO_C_COMPILER_PATH}\""
    "HYKO_INCLUDE_DIR=\"${HYKO_ENGINE_INCLUDE}\""
    "HYKO_SCRIPT_TEMPLATE=\"${HYKO_SCRIPT_TEMPLATE}\""
    "HYKO_BUILD_CONFIG=\"$<CONFIG>\""
    "HYKO_RUNTIME_EXE=\"$<TARGET_FILE:hyko_runtime>\""
)

hyko_set_warnings(editor)
hyko_set_sanitizers(editor)
hyko_copy_runtime_dlls(editor)
add_dependencies(editor hyko_runtime)
