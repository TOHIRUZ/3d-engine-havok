#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace engine {

struct Vertex {
    glm::vec3 position;
    glm::vec3 normal;
    glm::vec2 uv{0.0f};
    // W is the sign of the bitangent; zero when the mesh has no tangents.
    glm::vec4 tangent{0.0f};
};

// Triangles are counter-clockwise when seen from outside.
struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
};

MeshData makeCube();                                  // Edge length 1, centred.
MeshData makeSphere(int segments = 32, int rings = 16); // Diameter 1, centred.
MeshData makeCylinder(int segments = 48); // Diameter and height 1, axis along Y, centred.

} // namespace engine
