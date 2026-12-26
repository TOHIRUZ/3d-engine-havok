#pragma once

#include "assets/ModelLibrary.h"
#include "scene/Material.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace engine {

enum class Shape { Box, Sphere, Cylinder, Model };

struct Entity {
    std::uint32_t id = 0; // Assigned by Scene::add; stable while the scene is open.
    std::string name;
    Shape shape = Shape::Box;
    std::string model; // File of a Shape::Model, see ModelLibrary.
    glm::vec3 position{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 size{1.0f}; // Full extents in metres. Change it with resize().
    Material material; // Models bring their own materials and only use the color, as a tint.

    bool dynamic = false; // Moved by physics while the game runs; otherwise it stays in place.
    float density = 500.0f;
    float friction = 0.5f;
    float restitution = 0.0f;

    bool operator==(const Entity&) const = default;
};

struct Sun {
    float time = 10.0f;   // Hours, from 0 to 24. The sun rises in the east and is highest at 12.
    float heading = 0.0f; // Turns the sun's path around the vertical axis, in degrees.
    glm::vec3 color{1.0f}; // Tint; the atmosphere adds the reds of sunrise and sunset.
    float intensity = 6.5f;

    bool operator==(const Sun&) const = default;
};

// Unit vector towards the sun; it points below the horizon at night.
glm::vec3 directionToSun(const Sun& sun);

struct Scene {
    std::vector<Entity> entities;
    Sun sun;
    float visibility = 2000.0f; // Metres after which haze hides nearly everything.
    float exposure = 1.0f;      // Relative to an automatic exposure for the time of day.
    std::uint32_t nextId = 1;

    std::uint32_t add(Entity entity);
    void remove(std::uint32_t id);
    Entity* find(std::uint32_t id);
    Lighting lighting() const;

    // Compares the content; nextId is bookkeeping.
    bool operator==(const Scene& other) const {
        return entities == other.entities && sun == other.sun && visibility == other.visibility &&
               exposure == other.exposure;
    }
};

glm::mat4 transformMatrix(const Entity& entity);

// Sets the size and keeps it valid for the shape: spheres stay round, cylinders keep a circular
// base and models keep their proportions, following whichever component changed most.
void resize(Entity& entity, const glm::vec3& size);

struct SceneHit {
    std::uint32_t entity = 0;
    float distance = 0.0f;
};

// Nearest entity along the ray. The direction must be normalized.
std::optional<SceneHit> raycast(const Scene& scene, ModelLibrary& models, const glm::vec3& origin,
                                const glm::vec3& direction);

} // namespace engine
