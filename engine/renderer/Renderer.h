#pragma once

#include "assets/Model.h"
#include "renderer/Mesh.h"
#include "scene/Camera.h"
#include "scene/Material.h"

#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <utility>

namespace engine {

class Window;

struct MeshHandle {
    std::uint32_t index = 0;
};

struct TextureHandle {
    std::uint32_t index = 0; // Zero stands for "no texture".
};

// Everything the shaders know about a surface. Factors multiply the textures.
struct Surface {
    glm::vec4 baseColor{1.0f}; // Linear, with opacity.
    float roughness = 1.0f;
    float metallic = 0.0f;
    glm::vec3 emissive{0.0f};
    float normalScale = 1.0f;
    float occlusionStrength = 1.0f;
    AlphaMode alphaMode = AlphaMode::Opaque;
    float alphaCutoff = 0.5f;
    bool doubleSided = false;
    bool grid = false;
    bool terrain = false; // Ground whose look depends on height and slope.
    bool foliage = false; // Leaves: moved by the wind and lit from both sides.
    TextureHandle baseColorTexture;
    TextureHandle normalTexture;
    TextureHandle metallicRoughnessTexture;
    TextureHandle emissiveTexture;
    TextureHandle occlusionTexture;
};

// Part of the window in pixels, from the top left corner. Zero size means the whole window.
struct ViewRect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

// What nature adds to a view without being drawn as meshes.
struct Surroundings {
    bool sea = false;
    float seaLevel = 0.0f;
    float grass = 0.0f; // Grows on the terrain; from 0 to 1.
    float time = 0.0f;  // Seconds, moves wind and waves.
};

struct RendererConfig {
    bool validation = false;
    bool vsync = true;
};

// Vulkan 1.3 renderer: sky light, shadow cascades, a multisampled HDR scene, then tone mapping.
// No Vulkan type is exposed, so game and editor code stay independent of the graphics API.
class Renderer {
public:
    Renderer(Window& window, const RendererConfig& config);
    ~Renderer();

    MeshHandle createMesh(const MeshData& data);
    MeshHandle reserveMesh(); // Empty until updateMeshes().
    // Replaces the geometry of existing meshes. An empty mesh is allowed and draws nothing.
    // Waits for the graphics card, so it is not meant for every frame.
    void updateMeshes(std::span<const std::pair<MeshHandle, MeshData>> meshes);
    TextureHandle createTexture(const TextureData& texture);

    // Queues a mesh for the next render() call.
    void draw(MeshHandle mesh, const glm::mat4& transform, const Surface& surface);
    // Heights as in world/Terrain.h, for grass and the depth of the sea. Empty for no landscape.
    void setTerrainHeights(std::span<const float> heights, int samplesPerSide, float spacing);
    void setSurroundings(const Surroundings& surroundings);
    // Light bouncing between surfaces. On by default; turning it off helps slow graphics cards.
    void setGlobalIllumination(bool enabled);

    // Starts a frame of the user interface. Dear ImGui calls are valid from here until render().
    void beginUi();

    // Draws everything queued into the view rectangle, the interface on top, and presents the
    // result. The queue is empty afterwards.
    void render(const Camera& camera, const Lighting& lighting, const ViewRect& view = {});

    // Saves the next frame that render() presents as a BMP file.
    void captureNextFrame(std::filesystem::path path);
    bool capturePending() const;

    std::string deviceName() const;
    std::uint32_t validationErrorCount() const;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace engine
