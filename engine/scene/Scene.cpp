#include "scene/Scene.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace engine {
namespace {

// Each function works in a space where the shape spans -0.5 to 0.5 and returns the ray
// parameter where the ray enters it. Rays that start inside do not hit.

std::optional<float> hitBox(const glm::vec3& origin, const glm::vec3& direction) {
    float enter = -std::numeric_limits<float>::infinity();
    float exit = std::numeric_limits<float>::infinity();
    for (int axis = 0; axis < 3; ++axis) {
        if (direction[axis] == 0.0f) {
            if (std::abs(origin[axis]) > 0.5f) {
                return std::nullopt;
            }
            continue;
        }
        const float a = (-0.5f - origin[axis]) / direction[axis];
        const float b = (0.5f - origin[axis]) / direction[axis];
        enter = std::max(enter, std::min(a, b));
        exit = std::min(exit, std::max(a, b));
    }
    return enter <= exit && enter >= 0.0f ? std::optional(enter) : std::nullopt;
}

// Smaller root of a t^2 + 2 b t + c = 0.
std::optional<float> firstRoot(float a, float b, float c) {
    const float discriminant = b * b - a * c;
    if (a <= 0.0f || discriminant < 0.0f) {
        return std::nullopt;
    }
    return (-b - std::sqrt(discriminant)) / a;
}

std::optional<float> hitSphere(const glm::vec3& origin, const glm::vec3& direction) {
    const auto t = firstRoot(glm::dot(direction, direction), glm::dot(origin, direction),
                             glm::dot(origin, origin) - 0.25f);
    return t && *t >= 0.0f ? t : std::nullopt;
}

std::optional<float> hitCylinder(const glm::vec3& origin, const glm::vec3& direction) {
    std::optional<float> nearest;
    const auto consider = [&nearest](float t) {
        if (t >= 0.0f && (!nearest || t < *nearest)) {
            nearest = t;
        }
    };
    const glm::vec2 o(origin.x, origin.z);
    const glm::vec2 d(direction.x, direction.z);
    if (const auto t = firstRoot(glm::dot(d, d), glm::dot(o, d), glm::dot(o, o) - 0.25f)) {
        if (std::abs(origin.y + *t * direction.y) <= 0.5f) {
            consider(*t);
        }
    }
    if (direction.y != 0.0f && std::abs(origin.y) > 0.5f) {
        const float t = (std::copysign(0.5f, origin.y) - origin.y) / direction.y;
        const glm::vec2 cap = o + t * d;
        if (glm::dot(cap, cap) <= 0.25f) {
            consider(t);
        }
    }
    return nearest;
}

std::optional<float> hitModel(const Model& model, const glm::vec3& origin, const glm::vec3& direction) {
    // Most rays miss the box around the model, which saves looking at its triangles.
    const bool inside = glm::all(glm::lessThanEqual(glm::abs(origin), glm::vec3(0.5f)));
    if (!inside && !hitBox(origin, direction)) {
        return std::nullopt;
    }
    std::optional<float> nearest;
    for (std::size_t i = 0; i < model.collisionIndices.size(); i += 3) {
        const glm::vec3& a = model.collisionVertices[model.collisionIndices[i]];
        const glm::vec3 ab = model.collisionVertices[model.collisionIndices[i + 1]] - a;
        const glm::vec3 ac = model.collisionVertices[model.collisionIndices[i + 2]] - a;
        // Moeller-Trumbore intersection; both sides of a triangle count.
        const glm::vec3 p = glm::cross(direction, ac);
        const float determinant = glm::dot(ab, p);
        if (determinant == 0.0f) {
            continue;
        }
        const glm::vec3 toOrigin = origin - a;
        const float u = glm::dot(toOrigin, p) / determinant;
        const glm::vec3 q = glm::cross(toOrigin, ab);
        const float v = glm::dot(direction, q) / determinant;
        const float t = glm::dot(ac, q) / determinant;
        if (u >= 0.0f && v >= 0.0f && u + v <= 1.0f && t >= 0.0f && (!nearest || t < *nearest)) {
            nearest = t;
        }
    }
    return nearest;
}

} // namespace

glm::vec3 directionToSun(const Sun& sun) {
    // A late spring day at 45 degrees north.
    const float latitude = glm::radians(45.0f);
    const float declination = glm::radians(15.0f);
    const float hourAngle = glm::radians((sun.time - 12.0f) * 15.0f);
    const float up = std::sin(latitude) * std::sin(declination) +
                     std::cos(latitude) * std::cos(declination) * std::cos(hourAngle);
    const float south = std::sin(latitude) * std::cos(declination) * std::cos(hourAngle) -
                        std::cos(latitude) * std::sin(declination);
    const float east = -std::cos(declination) * std::sin(hourAngle);
    return glm::normalize(glm::angleAxis(glm::radians(sun.heading), glm::vec3(0, 1, 0)) * glm::vec3(east, up, south));
}

std::uint32_t Scene::add(Entity entity) {
    entity.id = nextId++;
    entities.push_back(std::move(entity));
    return entities.back().id;
}

void Scene::remove(std::uint32_t id) {
    std::erase_if(entities, [id](const Entity& entity) { return entity.id == id; });
}

Entity* Scene::find(std::uint32_t id) {
    const auto found = std::find_if(entities.begin(), entities.end(), [id](const Entity& e) { return e.id == id; });
    return found == entities.end() ? nullptr : &*found;
}

Lighting Scene::lighting() const {
    Lighting result;
    result.directionToSun = engine::directionToSun(sun);
    result.sunIlluminance = sun.color * sun.intensity;
    // A full moon stands opposite the sun. It is much brighter than the real one, whose light
    // would need an exposure that no display can show together with a lamp.
    result.directionToMoon = -result.directionToSun;
    result.moonIlluminance = glm::vec3(0.62f, 0.76f, 1.0f) * (sun.intensity * 0.012f);
    result.fogDensity = 3.0f / visibility; // exp(-3) leaves 5 % of the light.
    result.clouds = clouds;
    result.exposure = exposure;
    return result;
}

void setTerrain(Scene& scene, Terrain terrain) {
    scene.landscape.terrain = std::make_shared<const Terrain>(std::move(terrain));
    growPlants(scene);
}

void growPlants(Scene& scene) {
    Landscape& landscape = scene.landscape;
    landscape.plants.reset();
    if (!landscape.terrain) {
        return;
    }
    std::vector<Clearing> clearings;
    for (const Entity& entity : scene.entities) {
        const float radius = glm::length(glm::vec2(entity.size.x, entity.size.z)) * 0.5f;
        // Something that large is a floor or a wall around everything.
        constexpr float kLargest = 80.0f;
        if (!entity.dynamic && radius < kLargest) {
            clearings.push_back({{entity.position.x, entity.position.z}, radius});
        }
    }
    landscape.plants = std::make_shared<const std::vector<Plant>>(scatterPlants(
        *landscape.terrain, landscape.sea ? landscape.seaLevel : -1000.0f, landscape.plantDensity, clearings));
}

glm::mat4 transformMatrix(const Entity& entity) {
    return glm::scale(glm::translate(glm::mat4(1.0f), entity.position) * glm::mat4_cast(entity.rotation), entity.size);
}

void resize(Entity& entity, const glm::vec3& size) {
    constexpr float kMinSize = 0.01f;
    constexpr float kMaxSize = 10000.0f;
    glm::vec3 next = glm::clamp(glm::abs(size), kMinSize, kMaxSize);
    const glm::vec3 change = glm::abs(glm::log(next / entity.size));
    const int axis = change.y > change.x ? (change.z > change.y ? 2 : 1) : (change.z > change.x ? 2 : 0);
    if (entity.shape == Shape::Sphere) {
        next = glm::vec3(next[axis]);
    } else if (entity.shape == Shape::Cylinder) {
        next.x = next.z = change.z > change.x ? next.z : next.x;
    } else if (entity.shape == Shape::Model) {
        const float largest = std::max({entity.size.x, entity.size.y, entity.size.z});
        next = entity.size * glm::clamp(next[axis] / entity.size[axis], kMinSize / largest, kMaxSize / largest);
    }
    entity.size = next;
}

std::optional<SceneHit> raycast(const Scene& scene, ModelLibrary& models, const glm::vec3& origin,
                                const glm::vec3& direction) {
    std::optional<SceneHit> nearest;
    if (scene.landscape.terrain) {
        if (const std::optional<float> distance = scene.landscape.terrain->raycast(origin, direction)) {
            nearest = SceneHit{0, *distance};
        }
    }
    for (const Entity& entity : scene.entities) {
        // Scaling both by the inverse size keeps the ray parameter equal to the world distance.
        const glm::quat toLocal = glm::conjugate(entity.rotation);
        const glm::vec3 localOrigin = toLocal * (origin - entity.position) / entity.size;
        const glm::vec3 localDirection = toLocal * direction / entity.size;
        std::optional<float> distance;
        switch (entity.shape) {
        case Shape::Box: distance = hitBox(localOrigin, localDirection); break;
        case Shape::Sphere: distance = hitSphere(localOrigin, localDirection); break;
        case Shape::Cylinder: distance = hitCylinder(localOrigin, localDirection); break;
        case Shape::Model:
            if (const Model* model = models.find(entity.model)) {
                distance = hitModel(*model, localOrigin, localDirection);
            } else {
                distance = hitBox(localOrigin, localDirection); // Drawn as a box, too.
            }
            break;
        }
        if (distance && (!nearest || *distance < nearest->distance)) {
            nearest = SceneHit{entity.id, *distance};
        }
    }
    return nearest;
}

} // namespace engine
