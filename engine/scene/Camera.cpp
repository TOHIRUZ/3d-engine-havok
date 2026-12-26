#include "scene/Camera.h"

#include "platform/Window.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>

namespace engine {

glm::vec3 Camera::forward() const {
    return {-std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch)};
}

glm::vec3 Camera::right() const { return {std::cos(yaw), 0.0f, -std::sin(yaw)}; }

glm::vec3 Camera::up() const { return glm::cross(right(), forward()); }

glm::mat4 Camera::view() const { return glm::lookAt(position, position + forward(), up()); }

glm::mat4 Camera::projection(float aspect) const {
    const float f = 1.0f / std::tan(verticalFov * 0.5f);
    glm::mat4 result(0.0f);
    result[0][0] = f / aspect;
    result[1][1] = -f; // Vulkan's Y axis points down.
    result[2][3] = -1.0f;
    result[3][2] = nearPlane;
    return result;
}

void lookAround(Camera& camera, const Window& window) {
    constexpr float kRadiansPerPixel = 0.0025f;
    constexpr float kMaxPitch = glm::radians(89.0f);
    const glm::vec2 delta = window.mouseDelta() * kRadiansPerPixel;
    camera.yaw = std::remainder(camera.yaw - delta.x, glm::two_pi<float>());
    camera.pitch = glm::clamp(camera.pitch - delta.y, -kMaxPitch, kMaxPitch);
}

glm::vec2 walkingVelocity(const Camera& camera, const Window& window) {
    const glm::vec3 right = camera.right();
    const glm::vec2 side(right.x, right.z);
    const glm::vec2 ahead(right.z, -right.x);
    const glm::vec2 direction = ahead * static_cast<float>(window.isDown(Key::W) - window.isDown(Key::S)) +
                                side * static_cast<float>(window.isDown(Key::D) - window.isDown(Key::A));
    if (glm::dot(direction, direction) == 0.0f) {
        return direction;
    }
    return glm::normalize(direction) * (window.isDown(Key::Shift) ? 9.0f : 4.5f);
}

void FlyCameraController::update(Camera& camera, Window& window, float deltaTime, const Permissions& permissions) {
    looking_ = window.isDown(MouseButton::Right) &&
               (looking_ || (permissions.startLooking && window.wasPressed(MouseButton::Right)));
    window.captureCursor(looking_);
    if (looking_) {
        lookAround(camera, window);
    }
    if (!looking_ && !permissions.moveWhenNotLooking) {
        return;
    }
    speed_ = glm::clamp(speed_ * std::pow(1.2f, window.scrollDelta()), 0.5f, 200.0f);

    glm::vec3 direction(0.0f);
    direction += camera.forward() * static_cast<float>(window.isDown(Key::W) - window.isDown(Key::S));
    direction += camera.right() * static_cast<float>(window.isDown(Key::D) - window.isDown(Key::A));
    direction.y += static_cast<float>(window.isDown(Key::E) - window.isDown(Key::Q));
    if (glm::dot(direction, direction) > 0.0f) {
        const float speed = speed_ * (window.isDown(Key::Shift) ? 4.0f : 1.0f);
        camera.position += glm::normalize(direction) * speed * deltaTime;
    }
}

} // namespace engine
