#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <optional>
#include <vector>

namespace engine {

// A square landscape around the origin: heights on a regular grid. Sample (x, z) lies at
// ((x, z) - (kSamples - 1) / 2) * spacing.
struct Terrain {
    static constexpr int kSamples = 512; // Per side.

    float spacing = 2.0f; // Metres between samples.
    std::vector<float> heights = std::vector<float>(static_cast<std::size_t>(kSamples) * kSamples, 0.0f); // Row by row.

    float halfSize() const { return static_cast<float>(kSamples - 1) * 0.5f * spacing; }
    // The nearest sample when the coordinates lie outside.
    float sample(int x, int z) const;
    float height(float x, float z) const;
    glm::vec3 normal(float x, float z) const;
    // Distance along the normalized direction.
    std::optional<float> raycast(const glm::vec3& origin, const glm::vec3& direction) const;

    bool operator==(const Terrain&) const = default;
};

// A mountainous island that sinks below zero on all sides.
Terrain makeIsland(std::uint32_t seed);

enum class Brush { Raise, Lower, Smooth, Flatten };

// Shapes the ground around a point. The strength is in metres, or for Smooth and Flatten the
// fraction of the way to the goal; `level` is the height that Flatten aims for.
void sculpt(Terrain& terrain, Brush brush, const glm::vec2& center, float radius, float strength, float level);

// Smooth random values from 0 to 1 that change over a distance of about 1.
float valueNoise(const glm::vec2& position, std::uint32_t seed);
// A random number from 0 to 1 that only depends on the arguments.
float hashNoise(int x, int y, std::uint32_t seed);

} // namespace engine
