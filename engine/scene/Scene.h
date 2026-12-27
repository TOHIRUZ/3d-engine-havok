#pragma once

#include "assets/ModelLibrary.h"
#include "scene/Material.h"
#include "world/Terrain.h"
#include "world/Vegetation.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <array>
#include <cstdint>
#include <memory>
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
    Material material; // Models bring their own materials; they only use the color, as a tint, and the maps.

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

// Folders with texture maps for grass, soil, sand and rock, in this order.
using GroundMaterials = std::array<std::string, 4>;
inline const GroundMaterials kDefaultGround{"materials/grass", "materials/soil", "materials/sand", "materials/rock"};

// The ground, plants and sea. Change it with setTerrain() and growPlants(), which keep the plants
// on the ground. Terrain and plants are shared between copies of a scene, which keeps undo cheap.
struct Landscape {
    std::shared_ptr<const Terrain> terrain; // Null when the scene has no landscape.
    std::shared_ptr<const std::vector<Plant>> plants;
    bool sea = false;
    float seaLevel = 0.0f;
    float grass = 1.0f; // From 0 to 1, like the density of the plants.
    float plantDensity = 0.7f;
    GroundMaterials ground = kDefaultGround;

    bool operator==(const Landscape& other) const {
        const bool sameTerrain = terrain == other.terrain || (terrain && other.terrain && *terrain == *other.terrain);
        return sameTerrain && sea == other.sea && seaLevel == other.seaLevel && grass == other.grass &&
               plantDensity == other.plantDensity && ground == other.ground;
    }
};

struct Scene {
    std::vector<Entity> entities;
    Landscape landscape;
    Sun sun;
    float visibility = 2000.0f; // Metres after which haze hides nearly everything.
    float clouds = 0.4f;        // How much of the sky they cover, from 0 to 1.
    float exposure = 1.0f;      // Relative to an automatic exposure for the time of day.
    std::uint32_t nextId = 1;

    std::uint32_t add(Entity entity);
    void remove(std::uint32_t id);
    Entity* find(std::uint32_t id);
    Lighting lighting() const;

    // Compares the content; nextId is bookkeeping.
    bool operator==(const Scene& other) const {
        return entities == other.entities && landscape == other.landscape && sun == other.sun && visibility == other.visibility &&
               clouds == other.clouds && exposure == other.exposure;
    }
};

void setTerrain(Scene& scene, Terrain terrain);
// Spreads the plants again, after a change of the ground, the sea level or the density, or when
// something was built in the forest.
void growPlants(Scene& scene);

glm::mat4 transformMatrix(const Entity& entity);

// Sets the size and keeps it valid for the shape: spheres stay round, cylinders keep a circular
// base and models keep their proportions, following whichever component changed most.
void resize(Entity& entity, const glm::vec3& size);

struct SceneHit {
    std::uint32_t entity = 0; // Zero for the ground.
    float distance = 0.0f;
};

// Nearest entity or ground along the ray. The direction must be normalized.
std::optional<SceneHit> raycast(const Scene& scene, ModelLibrary& models, const glm::vec3& origin,
                                const glm::vec3& direction);

} // namespace engine
