#include "world/Terrain.h"

#include <algorithm>
#include <cmath>

namespace engine {
namespace {

float fractalNoise(glm::vec2 position, int octaves, std::uint32_t seed) {
    float sum = 0.0f;
    float weight = 0.5f;
    for (int i = 0; i < octaves; ++i) {
        sum += weight * valueNoise(position, seed + static_cast<std::uint32_t>(i));
        weight *= 0.5f;
        // Turning every octave hides the grid of the noise.
        position = glm::vec2(position.x * 1.6f - position.y * 1.2f, position.x * 1.2f + position.y * 1.6f);
    }
    return sum / (1.0f - weight * 2.0f);
}

// Sharp crests instead of round hills.
float ridgedNoise(glm::vec2 position, int octaves, std::uint32_t seed) {
    float sum = 0.0f;
    float weight = 0.5f;
    float previous = 1.0f;
    for (int i = 0; i < octaves; ++i) {
        const float ridge = 1.0f - std::abs(valueNoise(position, seed + static_cast<std::uint32_t>(i)) * 2.0f - 1.0f);
        previous *= ridge * ridge;
        sum += weight * previous;
        previous = std::min(previous * 1.6f, 1.0f);
        weight *= 0.5f;
        position = glm::vec2(position.x * 1.6f - position.y * 1.2f, position.x * 1.2f + position.y * 1.6f);
    }
    return sum;
}

} // namespace

float hashNoise(int x, int y, std::uint32_t seed) {
    std::uint32_t h = static_cast<std::uint32_t>(x) * 1597334677u ^ static_cast<std::uint32_t>(y) * 3812015801u ^
                      seed * 2654435769u;
    h = (h ^ h >> 16) * 0x45d9f3bu;
    h = (h ^ h >> 16) * 0x45d9f3bu;
    h ^= h >> 16;
    return static_cast<float>(h & 0xffffffu) / 16777215.0f;
}

float valueNoise(const glm::vec2& position, std::uint32_t seed) {
    const glm::vec2 cell = glm::floor(position);
    glm::vec2 f = position - cell;
    f = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
    const int x = static_cast<int>(cell.x);
    const int y = static_cast<int>(cell.y);
    return glm::mix(glm::mix(hashNoise(x, y, seed), hashNoise(x + 1, y, seed), f.x),
                    glm::mix(hashNoise(x, y + 1, seed), hashNoise(x + 1, y + 1, seed), f.x), f.y);
}

float Terrain::sample(int x, int z) const {
    x = std::clamp(x, 0, kSamples - 1);
    z = std::clamp(z, 0, kSamples - 1);
    return heights[static_cast<std::size_t>(z) * kSamples + static_cast<std::size_t>(x)];
}

// Interpolates over the same triangles as the mesh, the physics and shaders/terrain.glsl.
float Terrain::height(float x, float z) const {
    const glm::vec2 position = glm::vec2(x, z) / spacing + static_cast<float>(kSamples - 1) * 0.5f;
    const glm::vec2 cell = glm::floor(position);
    const glm::vec2 f = position - cell;
    const int cx = static_cast<int>(cell.x);
    const int cz = static_cast<int>(cell.y);
    const float h00 = sample(cx, cz);
    const float h11 = sample(cx + 1, cz + 1);
    if (f.x > f.y) {
        const float h10 = sample(cx + 1, cz);
        return h00 + (h10 - h00) * f.x + (h11 - h10) * f.y;
    }
    const float h01 = sample(cx, cz + 1);
    return h00 + (h01 - h00) * f.y + (h11 - h01) * f.x;
}

glm::vec3 Terrain::normal(float x, float z) const {
    return glm::normalize(glm::vec3(height(x - spacing, z) - height(x + spacing, z), 2.0f * spacing,
                                    height(x, z - spacing) - height(x, z + spacing)));
}

std::optional<float> Terrain::raycast(const glm::vec3& origin, const glm::vec3& direction) const {
    constexpr float kFarthest = 4000.0f;
    const auto above = [&](float along) {
        const glm::vec3 point = origin + direction * along;
        return point.y - height(point.x, point.z);
    };
    const auto inside = [&](float along) {
        const glm::vec3 point = origin + direction * along;
        return std::abs(point.x) <= halfSize() && std::abs(point.z) <= halfSize();
    };
    if (above(0.0f) < 0.0f) {
        return std::nullopt; // Looking from below the ground.
    }
    float before = 0.0f;
    while (before < kFarthest) {
        // High above the ground the steps can be longer.
        const float along = before + std::clamp(above(before) * 0.4f, spacing * 0.25f, 40.0f);
        if (above(along) < 0.0f) {
            float early = before;
            float late = along;
            for (int i = 0; i < 20; ++i) {
                const float middle = (early + late) * 0.5f;
                (above(middle) < 0.0f ? late : early) = middle;
            }
            return inside(late) ? std::optional(late) : std::nullopt;
        }
        before = along;
    }
    return std::nullopt;
}

Terrain makeIsland(std::uint32_t seed) {
    Terrain terrain;
    const float half = terrain.halfSize();
    for (int z = 0; z < Terrain::kSamples; ++z) {
        for (int x = 0; x < Terrain::kSamples; ++x) {
            const glm::vec2 position =
                (glm::vec2(x, z) - static_cast<float>(Terrain::kSamples - 1) * 0.5f) * terrain.spacing;
            // Bends the coordinates, which gives bays and capes instead of a circle.
            const glm::vec2 bend(fractalNoise(position / 260.0f, 3, seed + 100) - 0.5f,
                                 fractalNoise(position / 260.0f, 3, seed + 200) - 0.5f);
            const glm::vec2 bent = position + bend * 260.0f;
            const float inland = 1.0f - glm::length(bent) / (half * 0.78f); // 1 in the middle, 0 at the coast.

            const float hills = fractalNoise(position / 170.0f, 5, seed);
            const float crests = ridgedNoise(position / 330.0f + 7.0f, 6, seed + 300);
            const float land = glm::smoothstep(0.0f, 0.55f, inland);
            const float mountains = glm::smoothstep(0.25f, 0.85f, inland);
            float height = land * (4.0f + 26.0f * hills * hills) + mountains * crests * 165.0f;
            // A wide beach that keeps falling under water.
            height += inland > 0.0f ? std::min(inland * 24.0f, 3.0f) : std::max(inland * 60.0f, -34.0f);
            // Deep water at the border, wherever the coast is.
            height -= 50.0f * glm::smoothstep(0.86f, 1.0f, std::max(std::abs(position.x), std::abs(position.y)) / half);
            terrain.heights[static_cast<std::size_t>(z) * Terrain::kSamples + static_cast<std::size_t>(x)] = height;
        }
    }
    return terrain;
}

void sculpt(Terrain& terrain, Brush brush, const glm::vec2& center, float radius, float strength, float level) {
    const float offset = static_cast<float>(Terrain::kSamples - 1) * 0.5f;
    const glm::ivec2 first = glm::max(glm::ivec2(glm::floor((center - radius) / terrain.spacing + offset)), 0);
    const glm::ivec2 last =
        glm::min(glm::ivec2(glm::ceil((center + radius) / terrain.spacing + offset)), Terrain::kSamples - 1);
    const Terrain before = brush == Brush::Smooth ? terrain : Terrain{terrain.spacing, {}};
    for (int z = first.y; z <= last.y; ++z) {
        for (int x = first.x; x <= last.x; ++x) {
            const glm::vec2 position = (glm::vec2(x, z) - offset) * terrain.spacing;
            const float weight = 1.0f - glm::smoothstep(0.0f, 1.0f, glm::distance(position, center) / radius);
            float& height = terrain.heights[static_cast<std::size_t>(z) * Terrain::kSamples + static_cast<std::size_t>(x)];
            switch (brush) {
            case Brush::Raise: height += strength * weight; break;
            case Brush::Lower: height -= strength * weight; break;
            case Brush::Flatten: height = glm::mix(height, level, std::min(strength * weight, 1.0f)); break;
            case Brush::Smooth: {
                float sum = 0.0f;
                for (int dz = -1; dz <= 1; ++dz) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        sum += before.sample(x + dx, z + dz);
                    }
                }
                height = glm::mix(height, sum / 9.0f, std::min(strength * weight, 1.0f));
                break;
            }
            }
            height = std::clamp(height, -400.0f, 600.0f);
        }
    }
}

} // namespace engine
