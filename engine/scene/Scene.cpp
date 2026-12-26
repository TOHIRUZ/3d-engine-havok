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

} // namespace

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
    const float azimuth = glm::radians(sun.azimuth);
    const float elevation = glm::radians(sun.elevation);
    Lighting result;
    result.directionToSun = {std::cos(elevation) * std::sin(azimuth), std::sin(elevation),
                             std::cos(elevation) * std::cos(azimuth)};
    result.sunColor = sun.color * sun.intensity;
    result.exposure = exposure;
    return result;
}

glm::mat4 transformMatrix(const Entity& entity) {
    return glm::scale(glm::translate(glm::mat4(1.0f), entity.position) * glm::mat4_cast(entity.rotation), entity.size);
}

void resize(Entity& entity, const glm::vec3& size) {
    constexpr float kMinSize = 0.01f;
    constexpr float kMaxSize = 10000.0f;
    glm::vec3 next = glm::clamp(glm::abs(size), kMinSize, kMaxSize);
    const glm::vec3 change = glm::abs(glm::log(next / entity.size));
    if (entity.shape == Shape::Sphere) {
        const int axis = change.y > change.x ? (change.z > change.y ? 2 : 1) : (change.z > change.x ? 2 : 0);
        next = glm::vec3(next[axis]);
    } else if (entity.shape == Shape::Cylinder) {
        next.x = next.z = change.z > change.x ? next.z : next.x;
    }
    entity.size = next;
}

std::optional<SceneHit> raycast(const Scene& scene, const glm::vec3& origin, const glm::vec3& direction) {
    std::optional<SceneHit> nearest;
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
        }
        if (distance && (!nearest || *distance < nearest->distance)) {
            nearest = SceneHit{entity.id, *distance};
        }
    }
    return nearest;
}

} // namespace engine
