#pragma once

#include "scene/Material.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace engine {

enum class Shape { Box, Sphere, Cylinder };

struct Entity {
    std::uint32_t id = 0; // Assigned by Scene::add; stable while the scene is open.
    std::string name;
    Shape shape = Shape::Box;
    glm::vec3 position{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 size{1.0f}; // Full extents in metres. Change it with resize().
    Material material;

    bool dynamic = false; // Moved by physics while the game runs; otherwise it stays in place.
    float density = 500.0f;
    float friction = 0.5f;
    float restitution = 0.0f;

    bool operator==(const Entity&) const = default;
};

struct Sun {
    float azimuth = 52.0f;   // Degrees around the vertical axis.
    float elevation = 53.0f; // Degrees above the horizon.
    glm::vec3 color{1.0f, 0.865f, 0.69f};
    float intensity = 5.2f;

    bool operator==(const Sun&) const = default;
};

struct Scene {
    std::vector<Entity> entities;
    Sun sun;
    float exposure = 0.65f;
    std::uint32_t nextId = 1;

    std::uint32_t add(Entity entity);
    void remove(std::uint32_t id);
    Entity* find(std::uint32_t id);
    Lighting lighting() const;

    // Compares the content; nextId is bookkeeping.
    bool operator==(const Scene& other) const {
        return entities == other.entities && sun == other.sun && exposure == other.exposure;
    }
};

glm::mat4 transformMatrix(const Entity& entity);

// Sets the size and keeps it valid for the shape: spheres stay round and cylinders keep a
// circular base, following whichever component changed most.
void resize(Entity& entity, const glm::vec3& size);

struct SceneHit {
    std::uint32_t entity = 0;
    float distance = 0.0f;
};

// Nearest entity along the ray. The direction must be normalized.
std::optional<SceneHit> raycast(const Scene& scene, const glm::vec3& origin, const glm::vec3& direction);

} // namespace engine
