#pragma once

#include "scene/Material.h"

namespace engine {

// CPU counterpart of shaders/atmosphere.glsl; the constants in both must match.

// Fraction of the light arriving from this direction that reaches the ground.
glm::vec3 atmosphereTransmittance(const glm::vec3& direction);

// The one light bright enough to cast shadows, as it arrives at the ground.
struct DirectLight {
    glm::vec3 direction{0.0f, 1.0f, 0.0f};
    glm::vec3 illuminance{0.0f};
};
DirectLight dominantLight(const Lighting& lighting);

// Exposure that keeps the scene readable at every time of day while leaving night darker.
float automaticExposure(const Lighting& lighting);

} // namespace engine
