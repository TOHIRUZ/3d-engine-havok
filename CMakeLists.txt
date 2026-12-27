cmake_minimum_required(VERSION 3.24)
project(Engine LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Static MSVC runtime, so the sandbox runs without a redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

include(cmake/Dependencies.cmake)
include(cmake/Shaders.cmake)

add_library(engine STATIC
    engine/assets/FbxModel.cpp
    engine/assets/GltfModel.cpp
    engine/assets/Model.cpp
    engine/assets/Model.h
    engine/assets/ModelFormats.h
    engine/assets/ModelLibrary.cpp
    engine/assets/ModelLibrary.h
    engine/assets/SurfaceMaps.cpp
    engine/assets/SurfaceMaps.h
    engine/assets/TextureFiles.cpp
    engine/assets/TextureFiles.h
    engine/core/FixedTimestep.h
    engine/core/History.h
    engine/core/Log.cpp
    engine/core/Log.h
    engine/core/Path.cpp
    engine/core/Path.h
    engine/physics/PhysicsWorld.h
    engine/physics/jolt/JoltPhysicsWorld.cpp
    engine/platform/ErrorDialog.cpp
    engine/platform/ErrorDialog.h
    engine/platform/Window.cpp
    engine/platform/Window.h
    engine/renderer/Atmosphere.cpp
    engine/renderer/Atmosphere.h
    engine/renderer/Bloom.cpp
    engine/renderer/Bloom.h
    engine/renderer/DescriptorSets.cpp
    engine/renderer/DescriptorSets.h
    engine/renderer/GlobalIllumination.cpp
    engine/renderer/GlobalIllumination.h
    engine/renderer/Image.cpp
    engine/renderer/Image.h
    engine/renderer/Mesh.cpp
    engine/renderer/Mesh.h
    engine/renderer/PipelineBuilder.cpp
    engine/renderer/PipelineBuilder.h
    engine/renderer/Renderer.cpp
    engine/renderer/Renderer.h
    engine/renderer/SkyEnvironment.cpp
    engine/renderer/SkyEnvironment.h
    engine/renderer/TextureTable.cpp
    engine/renderer/TextureTable.h
    engine/renderer/VolumetricFog.cpp
    engine/renderer/VolumetricFog.h
    engine/renderer/VulkanDevice.cpp
    engine/renderer/VulkanDevice.h
    engine/scene/Camera.cpp
    engine/scene/Camera.h
    engine/scene/DemoScene.cpp
    engine/scene/DemoScene.h
    engine/scene/LandscapeRenderer.cpp
    engine/scene/LandscapeRenderer.h
    engine/scene/Material.h
    engine/scene/MaterialTextures.cpp
    engine/scene/MaterialTextures.h
    engine/scene/Scene.cpp
    engine/scene/Scene.h
    engine/scene/SceneFile.cpp
    engine/scene/SceneFile.h
    engine/scene/SceneRenderer.cpp
    engine/scene/SceneRenderer.h
    engine/scene/SceneRuntime.cpp
    engine/scene/SceneRuntime.h
    engine/ui/UiLayer.cpp
    engine/ui/UiLayer.h
    engine/world/Terrain.cpp
    engine/world/Terrain.h
    engine/world/Vegetation.cpp
    engine/world/Vegetation.h
    "${UI_FONT_HEADER}")
target_include_directories(engine PUBLIC engine)
target_link_libraries(engine PUBLIC glm::glm PRIVATE Jolt glfw vulkan_support imgui_support model_support nlohmann_json::nlohmann_json)
if(MSVC)
    target_compile_options(engine PRIVATE /W4 /permissive-)
    add_compile_options(/utf-8)
else()
    target_compile_options(engine PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
endif()
engine_add_shaders(engine
    shaders/bloom_down.comp
    shaders/bloom_up.comp
    shaders/depth.vert
    shaders/grass.vert
    shaders/grass.frag
    shaders/water.vert
    shaders/water.frag
    shaders/fog_scatter.comp
    shaders/fog_sum.comp
    shaders/voxel.vert
    shaders/voxel.frag
    shaders/voxel_light.comp
    shaders/mesh.vert
    shaders/mesh.frag
    shaders/shadow.vert
    shaders/shadow_mask.frag
    shaders/shadow_mask.vert
    shaders/sky_cube.comp
    shaders/sky_filter.comp
    shaders/fullscreen.vert
    shaders/sky.frag
    shaders/tonemap.frag)

add_executable(sandbox apps/sandbox/main.cpp)
target_link_libraries(sandbox PRIVATE engine imgui_support)

add_executable(editor apps/editor/main.cpp apps/editor/Editor.cpp apps/editor/Editor.h)
target_link_libraries(editor PRIVATE engine imgui_support)
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT editor)
# Both programs look for models and scenes in the folder they are started from.
set_target_properties(editor sandbox PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")

include(CTest)
if(BUILD_TESTING)
    add_executable(engine_tests tests/tests.cpp)
    target_link_libraries(engine_tests PRIVATE engine)
    target_compile_definitions(engine_tests PRIVATE MODELS_DIR="${CMAKE_SOURCE_DIR}/models"
                               MATERIALS_DIR="${CMAKE_SOURCE_DIR}/materials")
    add_test(NAME engine_tests COMMAND engine_tests)
endif()
