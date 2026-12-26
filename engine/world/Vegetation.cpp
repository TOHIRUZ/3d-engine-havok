#include "world/Vegetation.h"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>
#include <random>

namespace engine {
namespace {

using Random = std::mt19937;

float between(Random& random, float low, float high) {
    // Not std::uniform_real_distribution, whose results differ between standard libraries.
    return low + (high - low) * static_cast<float>(random() >> 8) / 16777215.0f;
}

glm::vec3 anyPerpendicular(const glm::vec3& direction) {
    return glm::normalize(glm::cross(direction, std::abs(direction.y) < 0.9f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0)));
}

void addBranch(MeshData& mesh, const glm::vec3& from, const glm::vec3& to, float startRadius, float endRadius, int sides) {
    const glm::vec3 axis = glm::normalize(to - from);
    const glm::vec3 u = anyPerpendicular(axis);
    const glm::vec3 v = glm::cross(axis, u);
    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
    for (int end = 0; end < 2; ++end) {
        for (int i = 0; i <= sides; ++i) {
            const float angle = static_cast<float>(i) / static_cast<float>(sides) * glm::two_pi<float>();
            const glm::vec3 normal = u * std::cos(angle) + v * std::sin(angle);
            const float radius = end == 0 ? startRadius : endRadius;
            mesh.vertices.push_back({(end == 0 ? from : to) + normal * radius, normal,
                                     {static_cast<float>(i) / static_cast<float>(sides), static_cast<float>(end) * glm::distance(from, to)}});
        }
    }
    const auto ring = static_cast<std::uint32_t>(sides + 1);
    for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(sides); ++i) {
        const std::uint32_t a = first + i;
        mesh.indices.insert(mesh.indices.end(), {a, a + 1, a + ring, a + 1, a + ring + 1, a + ring});
    }
}

// A flat piece with a picture of leaves. The normals point away from the middle of the crown,
// which shades it as one soft shape instead of many flat ones.
void addCard(MeshData& mesh, const glm::vec3& base, const glm::vec3& along, const glm::vec3& across,
             const glm::vec3& crownCenter) {
    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
    for (int i = 0; i < 4; ++i) {
        const float s = i == 1 || i == 2 ? 1.0f : 0.0f;
        const float t = i >= 2 ? 1.0f : 0.0f;
        const glm::vec3 position = base + across * (s - 0.5f) + along * t;
        const glm::vec3 outwards = position - crownCenter;
        const glm::vec3 normal = glm::normalize(outwards / std::max(glm::length(outwards), 1e-3f) + glm::vec3(0, 0.35f, 0));
        mesh.vertices.push_back({position, normal, {s, 1.0f - t}});
    }
    mesh.indices.insert(mesh.indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
}

struct Canvas {
    static constexpr int kSize = 256;
    TextureData texture{kSize, kSize, true, std::vector<std::uint8_t>(kSize * kSize * 4, 0)};

    explicit Canvas(const glm::vec3& background) {
        // Transparent pixels keep the color of the leaves, or edges would turn dark in the distance.
        for (int i = 0; i < kSize * kSize; ++i) {
            set(i, background, 0);
        }
    }
    void set(int pixel, const glm::vec3& color, std::uint8_t alpha) {
        for (int c = 0; c < 3; ++c) {
            texture.pixels[static_cast<std::size_t>(pixel * 4 + c)] =
                static_cast<std::uint8_t>(std::clamp(color[c], 0.0f, 1.0f) * 255.0f);
        }
        texture.pixels[static_cast<std::size_t>(pixel * 4 + 3)] = alpha;
    }
    // A pointed ellipse with a lighter middle line; coordinates go from 0 to 1, up is positive.
    void leaf(const glm::vec2& base, const glm::vec2& tip, float width, const glm::vec3& color) {
        const glm::vec2 axis = tip - base;
        const float len = glm::length(axis);
        const glm::vec2 low = glm::min(base, tip) - width;
        const glm::vec2 high = glm::max(base, tip) + width;
        for (int y = std::max(static_cast<int>((1 - high.y) * kSize), 0); y < std::min(static_cast<int>((1 - low.y) * kSize) + 1, kSize); ++y) {
            for (int x = std::max(static_cast<int>(low.x * kSize), 0); x < std::min(static_cast<int>(high.x * kSize) + 1, kSize); ++x) {
                const glm::vec2 p((static_cast<float>(x) + 0.5f) / kSize, 1.0f - (static_cast<float>(y) + 0.5f) / kSize);
                const float t = glm::dot(p - base, axis) / (len * len);
                const float side = ((p.x - base.x) * axis.y - (p.y - base.y) * axis.x) / len;
                if (t < 0 || t > 1 || std::abs(side) > width * std::sin(glm::pi<float>() * std::pow(t, 0.8f))) {
                    continue;
                }
                const float vein = std::abs(side) < width * 0.12f ? 1.25f : 1.0f;
                set(y * kSize + x, color * (0.8f + 0.35f * t) * vein * (side > 0 ? 1.0f : 0.88f), 255);
            }
        }
    }
};

TextureData leafTexture(Random& random, const glm::vec3& color) {
    Canvas canvas(color * 0.8f);
    canvas.leaf({0.5f, 0.0f}, {0.5f, 0.75f}, 0.012f, {0.3f, 0.22f, 0.14f});
    for (int i = 0; i < 150; ++i) {
        const float angle = between(random, 0.0f, glm::two_pi<float>());
        const float distance = std::sqrt(between(random, 0.0f, 1.0f)) * 0.38f;
        const glm::vec2 base = glm::vec2(0.5f) + distance * glm::vec2(std::cos(angle), std::sin(angle));
        const float turn = angle + between(random, -0.9f, 0.9f);
        const glm::vec2 tip = base + between(random, 0.08f, 0.13f) * glm::vec2(std::cos(turn), std::sin(turn));
        canvas.leaf(base, tip, between(random, 0.018f, 0.03f), color * between(random, 0.65f, 1.25f));
    }
    return std::move(canvas.texture);
}

TextureData needleTexture(Random& random, const glm::vec3& color) {
    Canvas canvas(color * 0.8f);
    const auto twig = [&](const glm::vec2& base, const glm::vec2& tip, float needles) {
        const glm::vec2 axis = glm::normalize(tip - base);
        const glm::vec2 side(axis.y, -axis.x);
        for (int i = 0; i < 90; ++i) {
            const float t = static_cast<float>(i) / 90.0f;
            const glm::vec2 start = glm::mix(base, tip, t);
            const float sign = i % 2 == 0 ? 1.0f : -1.0f;
            const glm::vec2 end = start + (side * sign + axis * 0.8f) * needles * (1.0f - 0.6f * t);
            canvas.leaf(start, end, 0.005f, color * between(random, 0.6f, 1.3f));
        }
        canvas.leaf(base, tip, 0.008f, {0.27f, 0.2f, 0.13f});
    };
    for (int i = 0; i < 9; ++i) {
        const float t = 0.06f + 0.1f * static_cast<float>(i);
        const float reach = 0.45f * (1.0f - t * 0.85f);
        twig({0.5f, t}, {0.5f + reach, t + reach * 0.55f}, 0.05f);
        twig({0.5f, t + 0.03f}, {0.5f - reach, t + 0.03f + reach * 0.55f}, 0.05f);
    }
    twig({0.5f, 0.0f}, {0.5f, 0.98f}, 0.06f);
    return std::move(canvas.texture);
}

TextureData barkTexture(const glm::vec3& color, std::uint32_t seed) {
    constexpr int kSize = 128;
    TextureData texture{kSize, kSize, true, {}};
    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            // Long furrows; the mirrored coordinate makes the picture repeat without a seam.
            const float across = std::abs(static_cast<float>(x) / kSize - 0.5f) * 2.0f;
            const float along = std::abs(static_cast<float>(y) / kSize - 0.5f) * 2.0f;
            const float furrow = valueNoise({across * 14.0f, along * 3.0f}, seed);
            const float grain = valueNoise({across * 40.0f, along * 20.0f}, seed + 1);
            const glm::vec3 shade = color * (0.35f + 0.75f * furrow + 0.25f * grain);
            for (int c = 0; c < 3; ++c) {
                texture.pixels.push_back(static_cast<std::uint8_t>(std::clamp(shade[c], 0.0f, 1.0f) * 255.0f));
            }
            texture.pixels.push_back(255);
        }
    }
    return texture;
}

TextureData rockTexture(std::uint32_t seed) {
    constexpr int kSize = 256;
    TextureData texture{kSize, kSize, true, {}};
    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            // Mirrored, so that the picture repeats without a seam.
            const glm::vec2 p = glm::abs(glm::vec2(x, y) / static_cast<float>(kSize) - 0.5f) * 2.0f;
            const glm::vec2 turned(p.x * 0.8f - p.y * 0.6f, p.x * 0.6f + p.y * 0.8f);
            float shade = 0.0f;
            for (std::uint32_t octave = 0; octave < 5; ++octave) {
                const float scale = static_cast<float>(1u << octave);
                shade += (valueNoise(turned * 5.0f * scale + 20.0f, seed + octave) - 0.5f) / std::sqrt(scale);
            }
            const float crack = std::abs(valueNoise(turned * 4.0f + 50.0f, seed + 9) - 0.5f) < 0.015f ? 0.6f : 1.0f;
            const float moss = glm::smoothstep(0.62f, 0.75f, valueNoise(p * 3.0f + 90.0f, seed + 10));
            const glm::vec3 color = glm::mix(glm::vec3(0.5f, 0.48f, 0.45f), glm::vec3(0.4f, 0.42f, 0.28f), moss) *
                                    (0.95f + 0.45f * shade) * crack;
            for (int c = 0; c < 3; ++c) {
                texture.pixels.push_back(static_cast<std::uint8_t>(std::clamp(color[c], 0.0f, 1.0f) * 255.0f));
            }
            texture.pixels.push_back(255);
        }
    }
    return texture;
}

ModelPart barkPart() {
    ModelPart part;
    part.material.metallic = 0.0f;
    part.material.roughness = 0.95f;
    part.material.baseColorTexture = 0;
    return part;
}

ModelPart leafPart() {
    ModelPart part;
    part.material.metallic = 0.0f;
    part.material.roughness = 0.75f;
    part.material.alphaMode = AlphaMode::Mask;
    part.material.alphaCutoff = 0.4f;
    part.material.doubleSided = true;
    part.material.baseColorTexture = 1;
    return part;
}

glm::vec3 randomDirection(Random& random) {
    const float y = between(random, -1.0f, 1.0f);
    const float angle = between(random, 0.0f, glm::two_pi<float>());
    const float r = std::sqrt(std::max(1.0f - y * y, 0.0f));
    return {r * std::cos(angle), y, r * std::sin(angle)};
}

void addLeafCloud(Random& random, MeshData& mesh, const glm::vec3& center, float radius, int cards, float cardSize,
                  const glm::vec3& crownCenter) {
    for (int i = 0; i < cards; ++i) {
        const glm::vec3 direction = randomDirection(random);
        const glm::vec3 along = glm::normalize(direction + glm::vec3(0, 0.3f, 0) + 0.5f * randomDirection(random));
        const glm::vec3 across = glm::normalize(glm::cross(along, randomDirection(random) + glm::vec3(0.01f)));
        const float size = cardSize * between(random, 0.8f, 1.25f);
        addCard(mesh, center + direction * radius * between(random, 0.3f, 0.85f) - along * size * 0.4f, along * size,
                across * size, crownCenter);
    }
}

void makeBroadleaf(PlantModel& plant, Random& random) {
    ModelPart bark = barkPart();
    ModelPart simpleBark = barkPart();
    ModelPart leaves = leafPart();
    ModelPart simpleLeaves = leafPart();
    const float height = between(random, 7.5f, 10.5f);
    const float trunkRadius = height * 0.026f;
    const glm::vec3 crown(0, height * 0.66f, 0);
    // The trunk bends a little and gets thinner.
    std::vector<glm::vec3> trunk{{0, -0.4f, 0}};
    for (int i = 1; i <= 5; ++i) {
        const float t = static_cast<float>(i) / 5.0f;
        trunk.push_back({between(random, -0.22f, 0.22f) * t, height * 0.8f * t, between(random, -0.22f, 0.22f) * t});
        const float r0 = trunkRadius * (1.0f - 0.75f * (t - 0.2f)) * (i == 1 ? 1.5f : 1.0f);
        const float r1 = trunkRadius * (1.0f - 0.75f * t);
        addBranch(bark.mesh, trunk[static_cast<std::size_t>(i - 1)], trunk.back(), r0, r1, 9);
    }
    addBranch(simpleBark.mesh, trunk.front(), trunk[4], trunkRadius * 1.2f, trunkRadius * 0.4f, 5);
    for (int i = 0; i < 11; ++i) {
        const float t = 0.38f + 0.6f * static_cast<float>(i) / 10.0f;
        const float place = t * 5.0f;
        const auto segment = std::min(static_cast<std::size_t>(place), std::size_t{4});
        const glm::vec3 from = glm::mix(trunk[segment], trunk[segment + 1], place - static_cast<float>(segment));
        const float angle = static_cast<float>(i) * 2.4f + between(random, -0.4f, 0.4f);
        const float reach = height * 0.3f * std::sin(glm::pi<float>() * std::clamp((t - 0.2f) / 0.95f, 0.0f, 1.0f));
        const glm::vec3 to = from + glm::vec3(std::cos(angle) * reach, reach * between(random, 0.35f, 0.75f), std::sin(angle) * reach);
        addBranch(bark.mesh, from, to, trunkRadius * 0.42f, trunkRadius * 0.12f, 5);
        const float cloud = height * between(random, 0.13f, 0.17f);
        addLeafCloud(random, leaves.mesh, to, cloud, 26, height * 0.125f, crown);
        addLeafCloud(random, simpleLeaves.mesh, to, cloud, 5, height * 0.25f, crown);
    }
    addLeafCloud(random, leaves.mesh, trunk.back(), height * 0.15f, 30, height * 0.125f, crown);
    addLeafCloud(random, simpleLeaves.mesh, trunk.back(), height * 0.15f, 6, height * 0.25f, crown);
    plant.detailed = {std::move(bark), std::move(leaves)};
    plant.simple = {std::move(simpleBark), std::move(simpleLeaves)};
    plant.textures.push_back(barkTexture({0.42f, 0.34f, 0.27f}, random()));
    plant.textures.push_back(leafTexture(random, glm::vec3(0.36f, 0.45f, 0.2f) * between(random, 0.85f, 1.1f)));
}

void makeConifer(PlantModel& plant, Random& random) {
    ModelPart bark = barkPart();
    ModelPart simpleBark = barkPart();
    ModelPart leaves = leafPart();
    ModelPart simpleLeaves = leafPart();
    const float height = between(random, 10.0f, 15.0f);
    const float radius = height * 0.018f;
    addBranch(bark.mesh, {0, -0.4f, 0}, {0, height * 0.97f, 0}, radius * 1.3f, radius * 0.1f, 8);
    addBranch(simpleBark.mesh, {0, -0.4f, 0}, {0, height * 0.9f, 0}, radius * 1.3f, radius * 0.2f, 4);
    const auto layers = [&](MeshData& mesh, int count, int perLayer, float widening) {
        for (int layer = 0; layer < count; ++layer) {
            const float t = static_cast<float>(layer) / static_cast<float>(count - 1);
            const float y = height * glm::mix(0.14f, 0.95f, t);
            const float reach = height * glm::mix(0.21f, 0.035f, std::pow(t, 0.85f)) * between(random, 0.88f, 1.12f);
            for (int i = 0; i < perLayer; ++i) {
                const float angle = (static_cast<float>(i) + 0.5f * static_cast<float>(layer % 2) + between(random, -0.2f, 0.2f)) /
                                    static_cast<float>(perLayer) * glm::two_pi<float>();
                const glm::vec3 out(std::cos(angle), 0, std::sin(angle));
                const glm::vec3 along = glm::normalize(out + glm::vec3(0, between(random, -0.45f, -0.15f) + 0.5f * t, 0)) * reach;
                const glm::vec3 across = glm::normalize(glm::cross(along, glm::vec3(0, 1, 0)) + glm::vec3(0, between(random, -0.5f, 0.5f), 0));
                addCard(mesh, {0, y, 0}, along, across * reach * widening, {0, y - reach * 0.8f, 0});
            }
        }
    };
    layers(leaves.mesh, 26, 8, 0.75f);
    layers(simpleLeaves.mesh, 12, 5, 1.25f);
    plant.detailed = {std::move(bark), std::move(leaves)};
    plant.simple = {std::move(simpleBark), std::move(simpleLeaves)};
    plant.textures.push_back(barkTexture({0.4f, 0.28f, 0.2f}, random()));
    plant.textures.push_back(needleTexture(random, glm::vec3(0.22f, 0.36f, 0.17f) * between(random, 0.9f, 1.15f)));
}

void makeBush(PlantModel& plant, Random& random) {
    ModelPart bark = barkPart();
    ModelPart leaves = leafPart();
    ModelPart simpleLeaves = leafPart();
    for (int i = 0; i < 6; ++i) {
        const float angle = static_cast<float>(i) * 1.05f + between(random, -0.3f, 0.3f);
        const glm::vec3 to(std::cos(angle) * 0.6f, between(random, 0.5f, 1.0f), std::sin(angle) * 0.6f);
        addBranch(bark.mesh, {0, -0.1f, 0}, to, 0.03f, 0.01f, 4);
        addLeafCloud(random, leaves.mesh, to, 0.5f, 12, 0.7f, {0, 0.3f, 0});
        addLeafCloud(random, simpleLeaves.mesh, to, 0.5f, 2, 1.2f, {0, 0.3f, 0});
    }
    plant.detailed = {std::move(bark), std::move(leaves)};
    plant.simple = {std::move(simpleLeaves)};
    plant.textures.push_back(barkTexture({0.36f, 0.28f, 0.2f}, random()));
    plant.textures.push_back(leafTexture(random, glm::vec3(0.34f, 0.41f, 0.18f) * between(random, 0.85f, 1.1f)));
}

void makeRock(PlantModel& plant, Random& random) {
    const std::uint32_t seed = random();
    const glm::vec3 stretch(between(random, 0.8f, 1.3f), between(random, 0.6f, 0.95f), between(random, 0.8f, 1.3f));
    const auto rock = [&](int segments, int rings) {
        ModelPart part;
        part.material.metallic = 0.0f;
        part.material.roughness = 0.92f;
        part.material.baseColorTexture = 0;
        part.mesh = makeSphere(segments, rings);
        for (Vertex& vertex : part.mesh.vertices) {
            const glm::vec3 d = glm::normalize(vertex.position);
            const auto bump = [&](float frequency, std::uint32_t layer) {
                return valueNoise(glm::vec2(d.x + d.z * 0.7f + 5.0f, d.y * 1.2f - d.z + 5.0f) * frequency, seed + layer);
            };
            // Cutting the ball with a few planes leaves flat faces and edges.
            float distance = 1.0f;
            Random planes(seed);
            for (int i = 0; i < 12; ++i) {
                const glm::vec3 plane = randomDirection(planes);
                const float facing = glm::dot(plane, d);
                if (facing > 0.05f) {
                    distance = std::min(distance, between(planes, 0.62f, 0.85f) / facing);
                }
            }
            vertex.position = d * stretch * (distance * (0.9f + 0.2f * bump(1.7f, 0)) + 0.05f * bump(6.0f, 1));
            vertex.uv = {d.x * 1.5f + d.y, d.z * 1.5f + d.y * 0.5f};
        }
        for (Vertex& vertex : part.mesh.vertices) {
            vertex.normal = glm::vec3(0.0f);
        }
        const std::vector<Vertex> shape = part.mesh.vertices;
        for (std::size_t i = 0; i + 2 < part.mesh.indices.size(); i += 3) {
            const auto corner = [&](std::size_t k) { return part.mesh.indices[i + k]; };
            const glm::vec3 normal = glm::cross(shape[corner(1)].position - shape[corner(0)].position,
                                                shape[corner(2)].position - shape[corner(0)].position);
            for (std::size_t k = 0; k < 3; ++k) {
                part.mesh.vertices[corner(k)].normal += normal;
            }
        }
        for (Vertex& vertex : part.mesh.vertices) {
            // The poles and the seam have vertices that belong to no triangle with an area.
            const float len = glm::length(vertex.normal);
            vertex.normal = len > 1e-6f ? vertex.normal / len : glm::normalize(vertex.position);
        }
        return part;
    };
    plant.detailed = {rock(36, 22)};
    plant.simple = {rock(12, 8)};
    plant.textures.push_back(rockTexture(seed));
}

} // namespace

PlantModel makePlant(PlantKind kind, int variant) {
    PlantModel plant;
    Random random(static_cast<std::uint32_t>(kind) * 1000 + static_cast<std::uint32_t>(variant) * 17 + 5);
    switch (kind) {
    case PlantKind::Broadleaf: makeBroadleaf(plant, random); break;
    case PlantKind::Conifer: makeConifer(plant, random); break;
    case PlantKind::Bush: makeBush(plant, random); break;
    case PlantKind::Rock: makeRock(plant, random); break;
    }
    return plant;
}

std::vector<Plant> scatterPlants(const Terrain& terrain, float seaLevel, float density,
                                 std::span<const Clearing> clearings) {
    constexpr float kCell = 6.5f;
    std::vector<Plant> plants;
    const int cells = static_cast<int>(terrain.halfSize() / kCell) - 1;
    for (int z = -cells; density > 0.0f && z <= cells; ++z) {
        for (int x = -cells; x <= cells; ++x) {
            const auto random = [&](std::uint32_t purpose) { return hashNoise(x, z, purpose); };
            const glm::vec2 place = (glm::vec2(x, z) + glm::vec2(random(1), random(2)) * 0.9f) * kCell;
            Plant plant;
            plant.position = {place.x, terrain.height(place.x, place.y), place.y};
            plant.yaw = random(3) * glm::two_pi<float>();
            plant.variant = static_cast<std::uint8_t>(random(4) * 2.999f);
            const float above = plant.position.y - seaLevel;
            const float up = terrain.normal(place.x, place.y).y;
            const float forest = valueNoise(place / 75.0f, 11) * 0.65f + valueNoise(place / 24.0f, 12) * 0.35f;
            const float chance = random(5);
            if (above > 3.2f && up > 0.8f && chance < density * glm::smoothstep(0.42f, 0.62f, forest)) {
                // Conifers take over higher up.
                const bool conifer = random(6) < glm::smoothstep(18.0f, 45.0f, above + 25.0f * (valueNoise(place / 60.0f, 13) - 0.5f));
                plant.kind = conifer ? PlantKind::Conifer : PlantKind::Broadleaf;
                plant.scale = 0.7f + 0.55f * random(7);
            } else if (above > 2.6f && up > 0.75f && chance < density * 0.16f) {
                plant.kind = PlantKind::Bush;
                plant.scale = 0.7f + 0.9f * random(7);
            } else if (above > -1.5f && chance > 1.0f - (up < 0.85f ? 0.12f : 0.025f) * density) {
                plant.kind = PlantKind::Rock;
                plant.scale = 0.4f + 2.2f * random(7) * random(7) * random(7);
            } else {
                continue;
            }
            // Crowns reach further than the trunk.
            const float room = plant.kind == PlantKind::Broadleaf || plant.kind == PlantKind::Conifer ? 2.5f : 0.8f;
            const bool blocked = std::any_of(clearings.begin(), clearings.end(), [&](const Clearing& clearing) {
                return glm::distance(clearing.center, place) < clearing.radius + room * plant.scale;
            });
            if (!blocked) {
                plants.push_back(plant);
            }
        }
    }
    return plants;
}

} // namespace engine
