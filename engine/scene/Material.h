#pragma once

#include <glm/glm.hpp>

namespace engine {

struct Material {
    glm::vec3 baseColor{0.8f}; // Linear, not sRGB.
    float roughness = 0.6f;
    float metallic = 0.0f;
    bool grid = false; // Overlays a one-metre world grid, for floors without textures.

    bool operator==(const Material&) const = default;
};

struct Lighting {
    glm::vec3 directionToSun{0.0f, 1.0f, 0.0f};
    glm::vec3 sunColor{5.0f};
    float exposure = 0.65f;
};

} // namespace engine
