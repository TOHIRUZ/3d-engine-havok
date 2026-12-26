#include "renderer/Mesh.h"

#include <glm/gtc/constants.hpp>

#include <cmath>

namespace engine {

MeshData makeCube() {
    MeshData mesh;
    for (int axis = 0; axis < 3; ++axis) {
        for (const float sign : {-1.0f, 1.0f}) {
            glm::vec3 normal(0.0f);
            normal[axis] = sign;
            glm::vec3 u(0.0f);
            u[(axis + 1) % 3] = 1.0f;
            const glm::vec3 v = glm::cross(normal, u);
            const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
            for (const glm::vec2 corner : {glm::vec2(-1, -1), glm::vec2(1, -1), glm::vec2(1, 1), glm::vec2(-1, 1)}) {
                mesh.vertices.push_back({0.5f * (normal + u * corner.x + v * corner.y), normal});
            }
            for (const std::uint32_t index : {0u, 1u, 2u, 0u, 2u, 3u}) {
                mesh.indices.push_back(base + index);
            }
        }
    }
    return mesh;
}

MeshData makeSphere(int segments, int rings) {
    MeshData mesh;
    for (int ring = 0; ring <= rings; ++ring) {
        const float theta = glm::pi<float>() * static_cast<float>(ring) / static_cast<float>(rings);
        for (int segment = 0; segment <= segments; ++segment) {
            const float phi = glm::two_pi<float>() * static_cast<float>(segment) / static_cast<float>(segments);
            const glm::vec3 normal(std::sin(theta) * std::cos(phi), std::cos(theta), std::sin(theta) * std::sin(phi));
            mesh.vertices.push_back({normal * 0.5f, normal});
        }
    }
    const auto stride = static_cast<std::uint32_t>(segments + 1);
    for (std::uint32_t ring = 0; ring < static_cast<std::uint32_t>(rings); ++ring) {
        for (std::uint32_t segment = 0; segment < static_cast<std::uint32_t>(segments); ++segment) {
            const std::uint32_t a = ring * stride + segment;
            const std::uint32_t b = a + stride;
            if (ring != 0) {
                mesh.indices.insert(mesh.indices.end(), {a, a + 1, b + 1});
            }
            if (ring + 1 != static_cast<std::uint32_t>(rings)) {
                mesh.indices.insert(mesh.indices.end(), {a, b + 1, b});
            }
        }
    }
    return mesh;
}

} // namespace engine
