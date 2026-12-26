#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace engine {

struct Vertex {
    glm::vec3 position;
    glm::vec3 normal;
};

// Triangles are counter-clockwise when seen from outside.
struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
};

MeshData makeCube();                                  // Edge length 1, centred.
MeshData makeSphere(int segments = 32, int rings = 16); // Diameter 1, centred.

} // namespace engine
