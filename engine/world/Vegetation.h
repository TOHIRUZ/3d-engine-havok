#pragma once

#include "assets/Model.h"
#include "world/Terrain.h"

#include <cstdint>
#include <span>
#include <vector>

namespace engine {

enum class PlantKind : std::uint8_t { Broadleaf, Conifer, Bush, Rock };
constexpr int kPlantKinds = 4;
constexpr int kPlantVariants = 3; // Different shapes of each kind.

// In metres, standing on the origin. The simple version is for the distance.
struct PlantModel {
    std::vector<ModelPart> detailed;
    std::vector<ModelPart> simple;
    std::vector<TextureData> textures;
};
PlantModel makePlant(PlantKind kind, int variant);

struct Plant {
    glm::vec3 position{0.0f};
    float yaw = 0.0f;
    float scale = 1.0f;
    PlantKind kind = PlantKind::Broadleaf;
    std::uint8_t variant = 0;
};

// Circle on the ground where nothing grows.
struct Clearing {
    glm::vec2 center{0.0f};
    float radius = 0.0f;
};

// Spreads plants and rocks over the land above the sea. The result only depends on the
// arguments, so that a scene does not have to store it. Density goes from 0 to 1.
std::vector<Plant> scatterPlants(const Terrain& terrain, float seaLevel, float density,
                                 std::span<const Clearing> clearings = {});

} // namespace engine
