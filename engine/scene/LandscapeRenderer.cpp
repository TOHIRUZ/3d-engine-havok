#include "scene/LandscapeRenderer.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace engine {
namespace {

// Colors of grass, soil, sand and rock without texture maps.
constexpr std::array<glm::vec3, 4> kPlainGround{glm::vec3(0.09f, 0.11f, 0.028f), glm::vec3(0.16f, 0.115f, 0.07f),
                                                glm::vec3(0.46f, 0.38f, 0.26f), glm::vec3(0.23f, 0.22f, 0.2f)};

// A square part of the terrain. Its edges hang down a little, which hides the gaps to
// neighbours with another level of detail.
MeshData chunkMesh(const Terrain& terrain, int firstX, int firstZ, int quads, int step) {
    MeshData mesh;
    const int count = quads / step;
    const float offset = static_cast<float>(Terrain::kSamples - 1) * 0.5f;
    const auto addVertex = [&](int column, int row, float drop) {
        const int x = std::min(firstX + column * step, Terrain::kSamples - 1);
        const int z = std::min(firstZ + row * step, Terrain::kSamples - 1);
        const glm::vec3 normal(terrain.sample(x - 1, z) - terrain.sample(x + 1, z), 2.0f * terrain.spacing,
                               terrain.sample(x, z - 1) - terrain.sample(x, z + 1));
        mesh.vertices.push_back({{(static_cast<float>(x) - offset) * terrain.spacing, terrain.sample(x, z) - drop,
                                  (static_cast<float>(z) - offset) * terrain.spacing},
                                 glm::normalize(normal)});
    };
    for (int row = 0; row <= count; ++row) {
        for (int column = 0; column <= count; ++column) {
            addVertex(column, row, 0.0f);
        }
    }
    const auto side = static_cast<std::uint32_t>(count + 1);
    for (std::uint32_t row = 0; row + 1 < side; ++row) {
        for (std::uint32_t column = 0; column + 1 < side; ++column) {
            const std::uint32_t corner = row * side + column;
            mesh.indices.insert(mesh.indices.end(), {corner, corner + side, corner + side + 1});
            mesh.indices.insert(mesh.indices.end(), {corner, corner + side + 1, corner + 1});
        }
    }
    const float drop = static_cast<float>(step) * terrain.spacing;
    for (int edge = 0; edge < 4; ++edge) {
        const auto place = [&](int i) {
            const std::array<glm::ivec2, 4> places{glm::ivec2(i, 0), glm::ivec2(count, i), glm::ivec2(count - i, count),
                                                   glm::ivec2(0, count - i)};
            return places[static_cast<std::size_t>(edge)];
        };
        const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
        for (int i = 0; i <= count; ++i) {
            addVertex(place(i).x, place(i).y, drop);
        }
        for (int i = 0; i < count; ++i) {
            const auto top = [&](int k) { return static_cast<std::uint32_t>(place(k).y * (count + 1) + place(k).x); };
            const std::uint32_t low = first + static_cast<std::uint32_t>(i);
            mesh.indices.insert(mesh.indices.end(), {top(i), top(i + 1), low + 1, top(i), low + 1, low});
        }
    }
    return mesh;
}

} // namespace

void LandscapeRenderer::updateTerrain(const std::shared_ptr<const Terrain>& terrain) {
    if (chunks_.empty()) {
        chunks_.resize(kChunks * kChunks);
        chunkCenters_.resize(chunks_.size());
        for (auto& chunk : chunks_) {
            for (MeshHandle& mesh : chunk) {
                mesh = renderer_.reserveMesh();
            }
        }
    }
    std::vector<std::pair<MeshHandle, MeshData>> updates;
    for (int index = 0; index < kChunks * kChunks; ++index) {
        const int firstX = index % kChunks * kQuads;
        const int firstZ = index / kChunks * kQuads;
        // One sample more on every side, because the normals look at the neighbours.
        bool changed = !terrain_ || terrain_->spacing != terrain->spacing;
        for (int z = std::max(firstZ - 1, 0); !changed && z <= std::min(firstZ + kQuads + 1, Terrain::kSamples - 1); ++z) {
            const int x = std::max(firstX - 1, 0);
            const int end = std::min(firstX + kQuads + 2, Terrain::kSamples);
            const auto start = static_cast<std::ptrdiff_t>(z) * Terrain::kSamples + x;
            changed = !std::equal(terrain->heights.begin() + start, terrain->heights.begin() + start + (end - x),
                                  terrain_->heights.begin() + start);
        }
        if (!changed) {
            continue;
        }
        const auto slot = static_cast<std::size_t>(index);
        for (int detail = 0; detail < kDetails; ++detail) {
            updates.emplace_back(chunks_[slot][static_cast<std::size_t>(detail)],
                                 chunkMesh(*terrain, firstX, firstZ, kQuads, 1 << detail));
        }
        const float middle = static_cast<float>(kQuads) * 0.5f - static_cast<float>(Terrain::kSamples - 1) * 0.5f;
        const float x = (static_cast<float>(firstX) + middle) * terrain->spacing;
        const float z = (static_cast<float>(firstZ) + middle) * terrain->spacing;
        chunkCenters_[slot] = {x, terrain->height(x, z), z};
    }
    if (!updates.empty()) {
        renderer_.updateMeshes(updates);
        renderer_.setTerrainHeights(terrain->heights, Terrain::kSamples, terrain->spacing);
    }
    terrain_ = terrain;
}

void LandscapeRenderer::loadPlants() {
    for (int kind = 0; kind < kPlantKinds; ++kind) {
        for (int variant = 0; variant < kPlantVariants; ++variant) {
            const bool rock = static_cast<PlantKind>(kind) == PlantKind::Rock;
            const PlantModel model = makePlant(static_cast<PlantKind>(kind), variant);
            std::vector<TextureHandle> textures;
            for (const TextureData& texture : model.textures) {
                textures.push_back(renderer_.createTexture(texture));
            }
            const auto load = [&](const std::vector<ModelPart>& parts) {
                std::vector<Part> result;
                for (const ModelPart& part : parts) {
                    Surface surface;
                    surface.roughness = part.material.roughness;
                    surface.metallic = part.material.metallic;
                    surface.alphaMode = part.material.alphaMode;
                    surface.alphaCutoff = part.material.alphaCutoff;
                    surface.doubleSided = part.material.doubleSided;
                    surface.foliage = part.material.alphaMode == AlphaMode::Mask;
                    if (part.material.baseColorTexture) {
                        surface.baseColorTexture = textures.at(*part.material.baseColorTexture);
                    }
                    if (const MaterialMaps* maps = surface.foliage || rock ? nullptr : materials_.find("materials/bark")) {
                        applyMaps(surface, *maps);
                    }
                    result.push_back({renderer_.createMesh(part.mesh), surface});
                }
                return result;
            };
            plantParts_.push_back({load(model.detailed), load(model.simple)});
        }
    }
}

void LandscapeRenderer::draw(const Landscape& landscape, const glm::vec3& cameraPosition, float time) {
    Surroundings surroundings;
    surroundings.sea = landscape.sea;
    surroundings.seaLevel = landscape.seaLevel;
    surroundings.time = time;
    if (landscape.terrain) {
        surroundings.grass = landscape.grass;
        for (std::size_t i = 0; i < surroundings.ground.size(); ++i) {
            const MaterialMaps* const maps = landscape.ground[i].empty() ? nullptr : materials_.find(landscape.ground[i]);
            surroundings.ground[i] = maps ? *maps : MaterialMaps{.averageColor = kPlainGround[i]};
        }
        if (landscape.terrain != terrain_) {
            updateTerrain(landscape.terrain);
        }
        Surface ground;
        ground.terrain = true;
        const float chunkSize = static_cast<float>(kQuads) * terrain_->spacing;
        for (std::size_t i = 0; i < chunks_.size(); ++i) {
            const float distance = std::max(glm::distance(cameraPosition, chunkCenters_[i]) / chunkSize - 1.0f, 0.0f);
            const int detail = std::clamp(static_cast<int>(std::log2(std::max(distance * 0.8f, 1.0f))), 0, kDetails - 1);
            renderer_.draw(chunks_[i][static_cast<std::size_t>(detail)], glm::mat4(1.0f), ground);
        }
    } else if (terrain_) {
        renderer_.setTerrainHeights({}, 0, 1.0f);
        terrain_.reset();
    }
    renderer_.setSurroundings(surroundings);

    if (landscape.plants && !landscape.plants->empty()) {
        if (plantParts_.empty()) {
            loadPlants();
        }
        for (const Plant& plant : *landscape.plants) {
            const float distance = glm::distance(plant.position, cameraPosition);
            const bool small = plant.kind == PlantKind::Bush || (plant.kind == PlantKind::Rock && plant.scale < 1.0f);
            if (small && distance > 220.0f) {
                continue;
            }
            const auto index = static_cast<std::size_t>(plant.kind) * kPlantVariants + plant.variant;
            const PlantParts& parts = plantParts_.at(index);
            const glm::mat4 transform =
                glm::scale(glm::rotate(glm::translate(glm::mat4(1.0f), plant.position), plant.yaw, glm::vec3(0, 1, 0)),
                           glm::vec3(plant.scale));
            const MaterialMaps& cliff = surroundings.ground[3]; // Rocks look like pieces of the mountains.
            const bool textured = plant.kind == PlantKind::Rock && cliff.color.index != 0;
            for (const Part& part : distance < (small ? 55.0f : 100.0f) ? parts.detailed : parts.simple) {
                Surface surface = part.surface;
                if (textured) {
                    surface.baseColor = glm::vec4(1.0f);
                    applyMaps(surface, cliff);
                }
                renderer_.draw(part.mesh, transform, surface);
            }
        }
    }
}

} // namespace engine
