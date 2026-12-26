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
                mesh.vertices.push_back({0.5f * (normal + u * corner.x + v * corner.y), normal, corner * 0.5f + 0.5f});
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
            mesh.vertices.push_back({normal * 0.5f, normal, {phi / glm::two_pi<float>(), theta / glm::pi<float>()}});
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

MeshData makeCylinder(int segments) {
    MeshData mesh;
    const auto rim = [segments](int i) {
        const float angle = glm::two_pi<float>() * static_cast<float>(i) / static_cast<float>(segments);
        return glm::vec3(std::cos(angle), 0.0f, std::sin(angle));
    };
    for (int i = 0; i <= segments; ++i) {
        const glm::vec3 normal = rim(i);
        const float u = static_cast<float>(i) / static_cast<float>(segments);
        mesh.vertices.push_back({normal * 0.5f + glm::vec3(0, 0.5f, 0), normal, {u, 0}});
        mesh.vertices.push_back({normal * 0.5f - glm::vec3(0, 0.5f, 0), normal, {u, 1}});
    }
    for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(segments); ++i) {
        const std::uint32_t top = i * 2;
        mesh.indices.insert(mesh.indices.end(), {top, top + 2, top + 3, top, top + 3, top + 1});
    }
    for (const float side : {1.0f, -1.0f}) {
        const glm::vec3 normal(0, side, 0);
        const auto center = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({normal * 0.5f, normal, {0.5f, 0.5f}});
        for (int i = 0; i <= segments; ++i) {
            const glm::vec3 point = rim(i) * 0.5f;
            mesh.vertices.push_back({point + normal * 0.5f, normal, {point.x + 0.5f, point.z + 0.5f}});
        }
        for (std::uint32_t i = 1; i <= static_cast<std::uint32_t>(segments); ++i) {
            const std::uint32_t a = center + i;
            if (side > 0.0f) {
                mesh.indices.insert(mesh.indices.end(), {center, a + 1, a});
            } else {
                mesh.indices.insert(mesh.indices.end(), {center, a, a + 1});
            }
        }
    }
    return mesh;
}

} // namespace engine
