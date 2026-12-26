# Third-party code, pinned to release tags and built from source.
# No Vulkan SDK is needed: headers, loader glue and the shader compiler come from here.
include(FetchContent)

function(engine_fetch name repository tag)
    FetchContent_Declare(${name}
        GIT_REPOSITORY https://github.com/${repository}.git
        GIT_TAG ${tag}
        GIT_SHALLOW TRUE
        SYSTEM
        ${ARGN})
    FetchContent_MakeAvailable(${name})
    set(${name}_SOURCE_DIR "${${name}_SOURCE_DIR}" PARENT_SCOPE)
endfunction()

# SOURCE_SUBDIR points at a folder without a CMakeLists.txt when only the files are wanted.
set(FILES_ONLY SOURCE_SUBDIR cmake-not-used)

set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_WAYLAND OFF CACHE BOOL "" FORCE)
engine_fetch(glfw glfw/glfw 3.4)

engine_fetch(glm g-truc/glm 1.0.3)
target_compile_definitions(glm INTERFACE GLM_FORCE_DEPTH_ZERO_TO_ONE GLM_ENABLE_EXPERIMENTAL)

set(ENABLE_ALL_WARNINGS OFF CACHE BOOL "" FORCE)
set(OVERRIDE_CXX_FLAGS OFF CACHE BOOL "" FORCE)
set(INTERPROCEDURAL_OPTIMIZATION OFF CACHE BOOL "" FORCE)
set(CPP_RTTI_ENABLED ON CACHE BOOL "" FORCE)
set(CPP_EXCEPTIONS_ENABLED ON CACHE BOOL "" FORCE)
set(FLOATING_POINT_EXCEPTIONS_ENABLED OFF CACHE BOOL "" FORCE)
set(GENERATE_DEBUG_SYMBOLS OFF CACHE BOOL "" FORCE)
set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
set(PROFILER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
set(ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(JPH_USE_DX12 OFF CACHE BOOL "" FORCE)
set(JPH_USE_VK OFF CACHE BOOL "" FORCE)
set(JPH_USE_MTL OFF CACHE BOOL "" FORCE)
set(JPH_USE_CPU_COMPUTE OFF CACHE BOOL "" FORCE)
engine_fetch(joltphysics jrouwe/JoltPhysics v5.7.0 SOURCE_SUBDIR Build)

set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
set(ENABLE_HLSL OFF CACHE BOOL "" FORCE)
set(BUILD_EXTERNAL OFF CACHE BOOL "" FORCE)
set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
set(GLSLANG_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
engine_fetch(glslang KhronosGroup/glslang vulkan-sdk-1.4.370.0)

engine_fetch(vulkan_headers KhronosGroup/Vulkan-Headers vulkan-sdk-1.4.370.0 ${FILES_ONLY})
engine_fetch(volk zeux/volk vulkan-sdk-1.4.370.0 ${FILES_ONLY})
engine_fetch(vma GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator v3.4.0 ${FILES_ONLY})
engine_fetch(vkbootstrap charles-lunarg/vk-bootstrap v1.4.372 ${FILES_ONLY})

engine_fetch(json nlohmann/json v3.12.0)

engine_fetch(cgltf jkuhlmann/cgltf v1.15 ${FILES_ONLY})
# stb has no releases.
FetchContent_Declare(stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG 21866938dc8288aec83f31bb02e655a0d3847cd7
    SYSTEM ${FILES_ONLY})
FetchContent_MakeAvailable(stb)
engine_fetch(ufbx ufbx/ufbx v0.25.0 ${FILES_ONLY})
add_library(model_support STATIC "${CMAKE_CURRENT_LIST_DIR}/model_support.cpp" "${ufbx_SOURCE_DIR}/ufbx.c")
target_include_directories(model_support SYSTEM PUBLIC "${cgltf_SOURCE_DIR}" "${stb_SOURCE_DIR}" "${ufbx_SOURCE_DIR}")

engine_fetch(imgui ocornut/imgui v1.93.1-docking ${FILES_ONLY})
# ImGuizmo's release tags lag behind Dear ImGui, so this is a commit from its main branch.
FetchContent_Declare(imguizmo
    GIT_REPOSITORY https://github.com/CedricGuillemet/ImGuizmo.git
    GIT_TAG 5b473bc30438dc128520b90b688745bca85c4a91
    SYSTEM ${FILES_ONLY})
FetchContent_MakeAvailable(imguizmo)

# Vulkan headers, volk (function loader), VMA (memory) and vk-bootstrap (device setup) in one target.
add_library(vulkan_support STATIC
    "${volk_SOURCE_DIR}/volk.c"
    "${vkbootstrap_SOURCE_DIR}/src/VkBootstrap.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/vma.cpp")
target_include_directories(vulkan_support SYSTEM PUBLIC
    "${vulkan_headers_SOURCE_DIR}/include"
    "${volk_SOURCE_DIR}"
    "${vma_SOURCE_DIR}/include"
    "${vkbootstrap_SOURCE_DIR}/src")
target_compile_definitions(vulkan_support PUBLIC
    VK_NO_PROTOTYPES VMA_STATIC_VULKAN_FUNCTIONS=0 VMA_DYNAMIC_VULKAN_FUNCTIONS=1)
target_link_libraries(vulkan_support PUBLIC ${CMAKE_DL_LIBS})

# Dear ImGui with its GLFW and Vulkan backends, plus the ImGuizmo transform handles.
add_library(imgui_support STATIC
    "${imgui_SOURCE_DIR}/imgui.cpp"
    "${imgui_SOURCE_DIR}/imgui_draw.cpp"
    "${imgui_SOURCE_DIR}/imgui_tables.cpp"
    "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
    "${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp"
    "${imguizmo_SOURCE_DIR}/src/ImGuizmo.cpp")
target_include_directories(imgui_support SYSTEM PUBLIC
    "${imgui_SOURCE_DIR}"
    "${imgui_SOURCE_DIR}/misc/cpp"
    "${imgui_SOURCE_DIR}/backends"
    "${imguizmo_SOURCE_DIR}/src")
target_compile_definitions(imgui_support PUBLIC IMGUI_IMPL_VULKAN_USE_VOLK)
target_link_libraries(imgui_support PUBLIC glfw vulkan_support)

# The interface font (Roboto, includes Cyrillic) is embedded like the shaders are.
add_executable(embed_font "${imgui_SOURCE_DIR}/misc/fonts/binary_to_compressed_c.cpp")
set(UI_FONT_HEADER "${CMAKE_BINARY_DIR}/generated/ui/font.h")
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/generated/ui")
add_custom_command(
    OUTPUT "${UI_FONT_HEADER}"
    COMMAND embed_font "${imgui_SOURCE_DIR}/misc/fonts/Roboto-Medium.ttf" ui_font > "${UI_FONT_HEADER}"
    DEPENDS embed_font
    COMMENT "Embedding the interface font"
    VERBATIM)
