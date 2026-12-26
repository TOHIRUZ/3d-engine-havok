#pragma once

#include "renderer/Mesh.h"
#include "scene/Camera.h"

#include <filesystem>
#include <memory>
#include <string>

namespace engine {

class Window;

struct Material {
    glm::vec3 baseColor{0.8f}; // Linear, not sRGB.
    float roughness = 0.6f;
    float metallic = 0.0f;
    bool grid = false; // Overlays a one-metre world grid, for floors without textures.
};

struct Lighting {
    glm::vec3 directionToSun = glm::normalize(glm::vec3(0.45f, 0.75f, 0.35f));
    glm::vec3 sunColor{5.2f, 4.5f, 3.6f};
    float exposure = 0.65f;
};

struct MeshHandle {
    std::uint32_t index = 0;
};

struct RendererConfig {
    bool validation = false;
    bool vsync = true;
};

// Vulkan 1.3 renderer: sun shadows, then a multisampled HDR scene, then tone mapping.
// No Vulkan type is exposed, so game and editor code stay independent of the graphics API.
class Renderer {
public:
    Renderer(Window& window, const RendererConfig& config);
    ~Renderer();

    MeshHandle createMesh(const MeshData& data);

    // Queues a mesh for the next render() call.
    void draw(MeshHandle mesh, const glm::mat4& transform, const Material& material);
    // Draws everything queued and presents it. The queue is empty afterwards.
    void render(const Camera& camera, const Lighting& lighting);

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
