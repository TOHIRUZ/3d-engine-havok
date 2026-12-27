#pragma once

#include "renderer/Renderer.h"
#include "scene/MaterialTextures.h"
#include "scene/Scene.h"
#include "world/Vegetation.h"

#include <array>
#include <memory>
#include <vector>

namespace engine {

// Draws the ground, plants and sea of a scene. The ground is cut into square chunks that get
// coarser with distance; after a change only the chunks that look different are built again.
class LandscapeRenderer {
public:
    LandscapeRenderer(Renderer& renderer, MaterialTextures& materials) : renderer_(renderer), materials_(materials) {}

    void draw(const Landscape& landscape, const glm::vec3& cameraPosition, float time);

private:
    static constexpr int kChunks = 16; // Per side.
    static constexpr int kQuads = 32;  // Per side of a chunk at full detail.
    static constexpr int kDetails = 4; // Each has half the quads of the one before.

    void updateTerrain(const std::shared_ptr<const Terrain>& terrain);
    void loadPlants();

    struct Part {
        MeshHandle mesh;
        Surface surface;
    };
    struct PlantParts {
        std::vector<Part> detailed;
        std::vector<Part> simple;
    };

    Renderer& renderer_;
    MaterialTextures& materials_;
    std::shared_ptr<const Terrain> terrain_; // What the meshes show.
    std::vector<std::array<MeshHandle, kDetails>> chunks_;
    std::vector<glm::vec3> chunkCenters_;
    std::vector<PlantParts> plantParts_; // By kind and variant.
};

} // namespace engine
