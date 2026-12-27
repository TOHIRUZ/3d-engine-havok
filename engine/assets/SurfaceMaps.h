#pragma once

#include "assets/Model.h"

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace engine {

// Texture maps of a material that covers large areas, such as bricks or grass. They repeat every
// `size` metres. A material is a folder with one image per map, named the way asset sites do it,
// and optionally a material.json with the values of MaterialInfo.
struct SurfaceMaps {
    TextureData color;
    std::optional<TextureData> normal; // Green points up.
    // Occlusion, roughness, metal and height in red, green, blue and alpha.
    TextureData surface;
    bool hasHeight = false;
    glm::vec3 averageColor{0.5f}; // Linear.
};

struct MaterialInfo {
    std::string name;    // Shown in the editor.
    float size = 2.0f;   // Metres after which the maps repeat.
    float depth = 0.04f; // Metres between the lowest and the highest point of the height map.
};

// Both throw std::runtime_error with a message for the user.
SurfaceMaps loadSurfaceMaps(const std::filesystem::path& folder);
MaterialInfo loadMaterialInfo(const std::filesystem::path& folder);

// Whether the folder holds at least a color map.
bool isMaterialFolder(const std::filesystem::path& folder);

// Copies materials to new folders inside `target` and returns those. A source is a folder with
// maps or one of the images; the other maps of its set are found by their names. Throws
// std::runtime_error with a message for the user.
std::vector<std::filesystem::path> importMaterials(std::span<const std::filesystem::path> sources,
                                                   const std::filesystem::path& target);

} // namespace engine
