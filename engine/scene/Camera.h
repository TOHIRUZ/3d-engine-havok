#pragma once

#include <glm/glm.hpp>

namespace engine {

class Window;

struct Camera {
    glm::vec3 position{0.0f};
    float yaw = 0.0f;   // Radians; 0 looks along -Z, positive turns left.
    float pitch = 0.0f; // Radians; positive looks up.
    float verticalFov = glm::radians(60.0f);
    float nearPlane = 0.1f;

    glm::vec3 forward() const;
    glm::vec3 right() const;
    glm::vec3 up() const;
    glm::mat4 view() const;
    // Vulkan clip space with reversed depth and no far plane: depth is 1 at the near plane and
    // approaches 0 at infinity, which keeps precision in very large scenes.
    glm::mat4 projection(float aspect) const;
};

// Editor-style flight: hold the right mouse button to look, WASD to move, Q/E for down/up,
// Shift to go faster, wheel to change the speed.
class FlyCameraController {
public:
    void update(Camera& camera, Window& window, float deltaTime);

private:
    float speed_ = 8.0f;
};

} // namespace engine
