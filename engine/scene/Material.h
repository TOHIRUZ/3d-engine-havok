#pragma once

#include <glm/glm.hpp>

#include <string>

namespace engine {

struct Material {
    glm::vec3 baseColor{0.8f}; // Linear, not sRGB. Tints the textures of a model.
    float roughness = 0.6f;
    float metallic = 0.0f;
    bool grid = false; // Overlays a one-metre world grid, for floors without textures.
    // Folder with texture maps, see SurfaceMaps.h; empty for a plain surface. The maps replace
    // roughness and metallic and are tinted by the color.
    std::string maps;
    float mapScale = 1.0f; // Enlarges the pattern of the maps.
    float relief = 1.0f;   // Strengthens or weakens their bumps.

    bool operator==(const Material&) const = default;
};

// Light that reaches the planet from outside; the renderer works out what the atmosphere does
// to it on the way down.
struct Lighting {
    glm::vec3 directionToSun{0.0f, 1.0f, 0.0f}; // May point below the horizon.
    glm::vec3 sunIlluminance{6.5f};
    glm::vec3 directionToMoon{0.0f, -1.0f, 0.0f};
    glm::vec3 moonIlluminance{0.0f};
    float fogDensity = 0.0015f; // Fraction of light lost per metre at ground level.
    float fogHeight = 60.0f;    // Metres in which the haze gets about three times thinner.
    float clouds = 0.0f;        // How much of the sky they cover, from 0 to 1.
    float exposure = 1.0f;      // Relative to an automatic exposure for the time of day.

    bool operator==(const Lighting&) const = default;
};

} // namespace engine
